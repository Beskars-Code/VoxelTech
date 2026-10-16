#include "UI/Widgets/SVoxelPlayerPreview.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"

namespace
{
	/** Degrees turned per Slate unit dragged. */
	constexpr float TurnPerUnit = 0.6f;
}

void SVoxelPlayerPreview::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	const float Height = FVoxelTheme::Px(FVoxelTheme::PreviewPixels);
	const float Width = FVoxelTheme::Px(FVoxelTheme::PreviewWidthPixels);
	// The picture is square with the player standing in its middle: only that middle part shows, so its empty sides take no room.
	const float Shown = Width / Height;
	Brush.ImageSize = FVector2D(Width, Height);
	Brush.SetUVRegion(FBox2f(FVector2f(0.5f - Shown / 2.f, 0.f), FVector2f(0.5f + Shown / 2.f, 1.f)));
	if (UVoxelItemsSubsystem* ItemsSubsystem = Items.Get())
	{
		// Only a change of clothes changes the picture.
		ChangedHandle = ItemsSubsystem->OnContainerChanged.AddLambda([this](uint64 Container)
		{
			bStale |= Items.IsValid() && Items->FindContainer(EContainerKindType::Equipment) == Container;
		});
	}
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(Width)
		.HeightOverride(Height)
		[
			SNew(SImage).Image(&Brush)
		]
	];
}

SVoxelPlayerPreview::~SVoxelPlayerPreview()
{
	if (UVoxelItemsSubsystem* ItemsSubsystem = Items.Get())
	{
		ItemsSubsystem->OnContainerChanged.Remove(ChangedHandle);
	}
}

void SVoxelPlayerPreview::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (bStale)
	{
		Draw();
	}
}

void SVoxelPlayerPreview::Draw()
{
	const UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	const FVoxelGameplayCore* Core = World.IsValid() ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
	const TOptional<uint64> Equipment = ItemsSubsystem ? ItemsSubsystem->FindContainer(EContainerKindType::Equipment) : TOptional<uint64>();
	if (!Core || !Equipment)
	{
		return;
	}
	bStale = false;
	const TArray<FString> Worn = ItemsSubsystem->ItemsIn(*Equipment);
	if (Picture)
	{
		Core->PaintEntityPicture(*Picture, Core->PlayerEntity(), Worn, Yaw);
		return;
	}
	// One texel per Slate unit of its height, so the picture is sharp at 1080p.
	const int32 Texels = FMath::RoundToInt32(FVoxelTheme::Px(FVoxelTheme::PreviewPixels));
	Picture.Reset(Core->CreateEntityPicture(Core->PlayerEntity(), Worn, Yaw, Texels));
	Brush.SetResourceObject(Picture.Get());
}

FReply SVoxelPlayerPreview::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bDragging = true;
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SVoxelPlayerPreview::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging)
	{
		return FReply::Unhandled();
	}
	bDragging = false;
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SVoxelPlayerPreview::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bDragging || FMath::IsNearlyZero(MouseEvent.GetCursorDelta().X))
	{
		return FReply::Unhandled();
	}
	Yaw = FMath::Fmod(Yaw + MouseEvent.GetCursorDelta().X * TurnPerUnit, 360.f);
	bStale = true;
	return FReply::Handled();
}
