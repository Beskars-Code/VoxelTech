#include "Hud/Look/SVoxelLookPanel.h"

#include "Building/VoxelBuildingComponent.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Hud/Look/VoxelLookDebug.h"
#include "Hud/Look/VoxelLookFriendly.h"
#include "ModuleBindings/Tables/WorldItemTable.g.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "WorldItems/VoxelWorldItemsSubsystem.h"

namespace
{
	/** The look-at panel's mode by name, set from the console; read by reference, so asking every frame costs nothing. */
	FString LookInfo = TEXT("debug");
	FAutoConsoleVariableRef CVarLookInfo(
		TEXT("voxel.Hud.LookInfo"), LookInfo,
		TEXT("What the HUD's look-at panel tells about the block or creature under the crosshair: debug (its raw data), friendly (its name and tags) or off."));

	UDbConnection* ConnectionOf(const UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Connection ? Connection->GetConnection() : nullptr;
	}

	bool IsSame(const TOptional<FVoxelLookTarget>& A, const TOptional<FVoxelLookTarget>& B)
	{
		if (!A || !B)
		{
			return A.IsSet() == B.IsSet();
		}
		return A->GetIndex() == B->GetIndex() && Visit([&B](const auto& Each) { return Each == B->Get<std::decay_t<decltype(Each)>>(); }, *A);
	}
}

void SVoxelLookPanel::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Building = InArgs._Building;
	Modes.Add(TEXT("debug"), MakeUnique<FVoxelLookDebug>());
	Modes.Add(TEXT("friendly"), MakeUnique<FVoxelLookFriendly>());
	Picture.ImageSize = FVector2D(FVoxelTheme::Px(FVoxelTheme::IconPixels));
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	// Hidden rather than collapsed while there is nothing to show, so the panel keeps a size and keeps ticking.
	ChildSlot
	[
		SNew(SVoxelBevel)
		.Visibility_Lambda([this]() { return Target && Mode ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
		.Style(EVoxelBevel::Raised)
		.Blur(true)
		.Padding(FMargin(Gap))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Gap, 0.f)
			[
				SNew(SImage)
				.Image(&Picture)
				.Visibility_Lambda([this]() { return Info.Picture.IsValid() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).TextStyle(&FVoxelTheme::BodyText()).Text_Lambda([this]() { return Info.Title; })
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.TextStyle(&FVoxelTheme::SmallText())
					.Text_Lambda([this]() { return Lines; })
					.Visibility_Lambda([this]() { return Lines.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
				]
			]
		]
	];
}

void SVoxelLookPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	const bool bModeChanged = ReadMode();
	TOptional<FVoxelLookTarget> Now = ReadTarget();
	if (!bModeChanged && !IsStale(InCurrentTime) && IsSame(Now, Target))
	{
		return;
	}
	Target = MoveTemp(Now);
	Describe();
	DescribedAt = InCurrentTime;
}

bool SVoxelLookPanel::IsStale(double Now) const
{
	const float Every = Mode ? Mode->RefreshSeconds() : 0.f;
	return Target && Every > 0.f && Now - DescribedAt >= Every;
}

TOptional<FVoxelLookTarget> SVoxelLookPanel::ReadTarget() const
{
	if (const TOptional<uint64> Creature = Building.IsValid() ? Building->GetAimedCreature() : TOptional<uint64>())
	{
		return FVoxelLookTarget(TInPlaceType<FVoxelLookCreature>(), FVoxelLookCreature{*Creature});
	}
	if (const TOptional<FVoxelLookPile> Pile = ReadPile())
	{
		return FVoxelLookTarget(TInPlaceType<FVoxelLookPile>(), *Pile);
	}
	return ReadBlock();
}

TOptional<FVoxelLookTarget> SVoxelLookPanel::ReadBlock() const
{
	const UVoxelTerrainSubsystem* Terrain = World.IsValid() ? World->GetSubsystem<UVoxelTerrainSubsystem>() : nullptr;
	const TOptional<UVoxelBuildingComponent::FTarget>* Aimed = Building.IsValid() ? &Building->GetTarget() : nullptr;
	if (!Terrain || !Aimed || !Aimed->IsSet())
	{
		return {};
	}
	const FVoxelLookBlock Block{(*Aimed)->Block, (*Aimed)->Face, Terrain->BlockAt((*Aimed)->Block)};
	return FVoxelLookTarget(TInPlaceType<FVoxelLookBlock>(), Block);
}

TOptional<FVoxelLookPile> SVoxelLookPanel::ReadPile() const
{
	const TOptional<uint64> Pile = AimedPile();
	UDbConnection* Db = ConnectionOf(World.Get());
	// A pile just picked up may still be drawn for a moment; its row is gone already.
	const FWorldItemType Row = Pile && Db ? Db->Db->WorldItem->Id->Find(*Pile) : FWorldItemType();
	return Pile && Row.Id == *Pile ? TOptional<FVoxelLookPile>(FVoxelLookPile{Row.Id, Row.Count}) : TOptional<FVoxelLookPile>();
}

TOptional<uint64> SVoxelLookPanel::AimedPile() const
{
	const APawn* Pawn = Building.IsValid() ? Cast<APawn>(Building->GetOwner()) : nullptr;
	const UVoxelWorldItemsSubsystem* WorldItems = World.IsValid() ? World->GetSubsystem<UVoxelWorldItemsSubsystem>() : nullptr;
	if (!Pawn || !WorldItems)
	{
		return {};
	}
	// Piles do not stop the aim (breaking and placing go on to the block behind), so only one nearer than that block shows.
	const TOptional<UVoxelBuildingComponent::FTarget>& Aimed = Building->GetTarget();
	const double Reach = (Aimed ? Aimed->Distance : UVoxelBuildingComponent::ReachBlocks) * FVoxelTerrainCore::BlockSize;
	return WorldItems->FindAimed(Pawn->GetPawnViewLocation(), Pawn->GetControlRotation().Vector(), Reach);
}

bool SVoxelLookPanel::ReadMode()
{
	if (LookInfo == ModeName)
	{
		return false;
	}
	ModeName = LookInfo;
	const TUniquePtr<IVoxelLookMode>* Found = Modes.Find(ModeName);
	Mode = Found ? Found->Get() : nullptr;
	return true;
}

void SVoxelLookPanel::Describe()
{
	UWorld* Shown = World.Get();
	Info = Target && Mode && Shown ? Visit([this, Shown](const auto& Each) { return Mode->Describe(*Shown, Each); }, *Target) : FVoxelLookInfo();
	Lines = FText::Join(FText::FromString(TEXT("\n")), Info.Lines);
	Picture.SetResourceObject(Info.Picture.Get());
}
