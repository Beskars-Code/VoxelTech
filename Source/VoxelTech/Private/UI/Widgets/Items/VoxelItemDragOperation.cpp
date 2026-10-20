#include "UI/Widgets/Items/VoxelItemDragOperation.h"

#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Items/VoxelItemsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<FVoxelItemDragOperation> FVoxelItemDragOperation::New(const SWidget& Widget, const TOptional<FVoxelItemDragSource>& InSource, const FString& InItem, UTexture2D* Icon, uint32 Count,
	const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	const FVector2D Pointer(MouseEvent.GetScreenSpacePosition());
	const FVector2D Corner(Geometry.GetAbsolutePosition());
	const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Widget.AsShared());
	const float Dpi = Window && Window->GetNativeWindow() ? Window->GetNativeWindow()->GetDPIScaleFactor() : 1.f;
	const float Scale = Geometry.Scale / (FSlateApplication::Get().GetApplicationScale() * Dpi);
	const TSharedRef<FVoxelItemDragOperation> Operation = MakeShared<FVoxelItemDragOperation>();
	Operation->Source = InSource;
	Operation->Item = InItem;
	Operation->Grab = Corner - Pointer;
	Operation->DecoratorPosition = Corner;
	Operation->IconBrush.ImageSize = FVector2D(FVoxelTheme::Px(FVoxelTheme::IconPixels));
	Operation->IconBrush.DrawAs = ESlateBrushDrawType::Image;
	Operation->IconBrush.SetResourceObject(Icon);
	const float Side = FVoxelTheme::Px(FVoxelTheme::SlotPixels);
	// The same size and places as in the slot: the icon in the middle, the count in the bottom-right corner.
	Operation->Decorator = SNew(SDPIScaler)
		.DPIScale(Scale)
		[
			SNew(SBox)
			.WidthOverride(Side)
			.HeightOverride(Side)
			.Padding(FVoxelTheme::Px(FVoxelTheme::EdgePixels))
			[
				SNew(SOverlay)
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SImage).Image(&Operation->IconBrush)
				]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)
				[
					SNew(STextBlock)
					.Text(FText::AsNumber(Count))
					.TextStyle(&FVoxelTheme::BodyText())
					.ColorAndOpacity(FVoxelTheme::CountText())
					.Visibility(Count > 1 ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
				]
			]
		];
	Operation->Construct();
	return Operation;
}

bool FVoxelItemDragOperation::IsFrom(const TOptional<uint64>& InContainer, uint32 InSlot) const
{
	return Source && InContainer && *InContainer == Source->Container && InSlot == Source->Slot;
}

void FVoxelItemDragOperation::DropInto(UVoxelItemsSubsystem& Items, uint64 Container, uint32 Slot) const
{
	if (!Source)
	{
		Items.CreativePlace(Item, Container, Slot);
		return;
	}
	const FItemStackType* Stack = Items.StackAt(Source->Container, Source->Slot);
	if (Stack && Stack->Item == Item)
	{
		Items.MoveStack(Source->Container, Source->Slot, Container, Slot);
	}
}

void FVoxelItemDragOperation::OnDragged(const FDragDropEvent& DragDropEvent)
{
	DecoratorPosition = FVector2D(DragDropEvent.GetScreenSpacePosition()) + Grab;
}
