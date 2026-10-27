#include "Hud/SVoxelHud.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Building/VoxelBuildingComponent.h"
#include "Chat/SVoxelChatBox.h"
#include "Crafting/SVoxelCraftQueue.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Hud/Look/SVoxelLookPanel.h"
#include "Inventory/SVoxelWorldStrip.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Map/SVoxelMinimap.h"
#include "Player/SVoxelStatBars.h"
#include "Player/VoxelCharacter.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/Items/SVoxelItemSlot.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelHud"

namespace
{
	constexpr int32 HotbarSlots = 9;
	/** The world's values under the minimap, two to a row. */
	constexpr int32 WorldColumns = 2;

	const FSlateBrush* White()
	{
		return FCoreStyle::Get().GetBrush("GenericWhiteBox");
	}
}

void SVoxelHud::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Player = InArgs._Player;
	Building = InArgs._Building;
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	const float Margin = FVoxelTheme::Px(FVoxelTheme::SideMarginPixels);
	const float Corner = FVoxelTheme::Px(FVoxelTheme::HudCornerPixels);
	// A centered slot's top padding moves its middle down by half: the bar sits a gap under the ring.
	const float UnderRing = FVoxelTheme::Px(FVoxelTheme::CrosshairPixels) + Gap * 2.f;
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			BuildCrosshair()
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.f, UnderRing, 0.f, 0.f)
		[
			BuildBreakProgress()
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::SlotPixels) * 3.f)
		[
			BuildWaitingMessage()
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.f, Margin, 0.f, 0.f)
		[
			SNew(SVoxelLookPanel).World(World).Building(Building).Visibility(WhileAiming())
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(Corner)
		[
			BuildWorldCorner()
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(Corner)
		[
			// The inventory shows the bars itself while it is open.
			SNew(SBox)
			.WidthOverride(FVoxelTheme::Px(FVoxelTheme::HudStatsWidthPixels))
			.Visibility(UnlessCovered())
			[
				SNew(SVoxelStatBars).World(World)
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(Margin)
		[
			SNew(SVoxelChatBox).World(World).Player(Player).Visibility(UnlessHidden())
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, Gap)
		[
			// The craft queue rides on the hotbar; the inventory shows both itself (its belt and its queue) while it is open.
			SNew(SVerticalBox)
			.Visibility(UnlessCovered())
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, Gap)
			[
				SNew(SVoxelCraftQueue).World(World).Items(World.IsValid() ? World->GetSubsystem<UVoxelItemsSubsystem>() : nullptr)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				BuildHotbar()
			]
		]
	];
}

TSharedRef<SWidget> SVoxelHud::BuildCrosshair() const
{
	const float Size = FVoxelTheme::Px(FVoxelTheme::CrosshairPixels);
	// A box rounded into a circle, drawn as its outline only.
	static const FSlateRoundedBoxBrush Ring(FLinearColor::Transparent, Size / 2.f, FVoxelTheme::Crosshair(), FVoxelTheme::Px(FVoxelTheme::CrosshairLinePixels), FVector2f(Size));
	return SNew(SBox)
		.WidthOverride(Size)
		.HeightOverride(Size)
		.Visibility(WhileAiming())
		[
			SNew(SImage).Image(&Ring)
		];
}

TSharedRef<SWidget> SVoxelHud::BuildBreakProgress() const
{
	const TWeakObjectPtr<UVoxelBuildingComponent> WeakBuilding = Building;
	return SNew(SBox)
		.HeightOverride(FVoxelTheme::Px(FVoxelTheme::CrosshairLinePixels) * 2.f)
		.Visibility(WhileAiming())
		.WidthOverride_Lambda([WeakBuilding]()
		{
			const float Progress = WeakBuilding.IsValid() ? WeakBuilding->GetBreakProgress() : 0.f;
			return FOptionalSize(FVoxelTheme::Px(FVoxelTheme::ProgressWidthPixels) * Progress);
		})
		[
			// Tinted when the item in hand will not make the block drop: it needs a better tool.
			SNew(SImage)
			.Image(White())
			.ColorAndOpacity_Lambda([WeakBuilding]()
			{
				const bool bDrops = !WeakBuilding.IsValid() || WeakBuilding->WillBreakDrop();
				return FSlateColor(bDrops ? FVoxelTheme::ProgressBar() : FVoxelTheme::NoDropProgress());
			})
		];
}

TSharedRef<SWidget> SVoxelHud::BuildWorldCorner() const
{
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	// The inventory covers the right edge with its item list, and shows the world over the player's picture.
	// The world strip under the minimap is as wide as the minimap's frame.
	return SNew(SVerticalBox)
		.Visibility(UnlessCovered())
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVoxelMinimap).World(World).Player(Player)
		]
		// No glass: the values' shadows keep them readable over the world.
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Gap, 0.f, 0.f)
		[
			SNew(SVoxelWorldStrip).World(World).Columns(WorldColumns)
		];
}

TSharedRef<SWidget> SVoxelHud::BuildWaitingMessage() const
{
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	const TWeakObjectPtr<ULocalPlayer> WeakPlayer = Player;
	auto WaitedSeconds = [WeakWorld, WeakPlayer]() -> TOptional<double>
	{
		const APlayerController* Controller = WeakPlayer.IsValid() && WeakWorld.IsValid() ? WeakPlayer->GetPlayerController(WeakWorld.Get()) : nullptr;
		const AVoxelCharacter* Character = Controller ? Cast<AVoxelCharacter>(Controller->GetPawn()) : nullptr;
		const TOptional<double> Since = Character ? Character->GetWaitingSince() : TOptional<double>();
		return Since ? WeakWorld->GetTimeSeconds() - *Since : TOptional<double>();
	};
	return SNew(SVoxelBevel)
		.Visibility_Lambda([WaitedSeconds]() { return WaitedSeconds() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		.Style(EVoxelBevel::Flat)
		.Blur(true)
		.Padding(FMargin(FVoxelTheme::Px(FVoxelTheme::GapPixels)))
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::BodyText())
			.Justification(ETextJustify::Center)
			.Text_Lambda([WaitedSeconds]()
			{
				const bool bLong = WaitedSeconds().Get(0.0) >= FVoxelTheme::WaitingHintSeconds;
				return bLong ? LOCTEXT("WaitingLong", "Loading the land here...\nIs the world generator running? (worldgen --follow)")
					: LOCTEXT("Waiting", "Loading the land here...");
			})
		];
}

TSharedRef<SWidget> SVoxelHud::BuildHotbar() const
{
	UVoxelItemsSubsystem* Items = World.IsValid() ? World->GetSubsystem<UVoxelItemsSubsystem>() : nullptr;
	const TWeakObjectPtr<UVoxelItemsSubsystem> WeakItems = Items;
	const TAttribute<TOptional<uint64>> Hotbar = TAttribute<TOptional<uint64>>::CreateLambda([WeakItems]()
	{
		return WeakItems.IsValid() ? WeakItems->FindContainer(EContainerKindType::Hotbar) : TOptional<uint64>();
	});
	const float Frame = FVoxelTheme::Px(FVoxelTheme::SelectedFramePixels);
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 Slot = 0; Slot < HotbarSlots; ++Slot)
	{
		const TWeakObjectPtr<UVoxelBuildingComponent> WeakBuilding = Building;
		Row->AddSlot().AutoWidth()
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image(White())
				.ColorAndOpacity(FVoxelTheme::SelectedFrame())
				.Visibility_Lambda([WeakBuilding, Slot]()
				{
					return WeakBuilding.IsValid() && WeakBuilding->GetSelectedSlot() == Slot ? EVisibility::HitTestInvisible : EVisibility::Hidden;
				})
			]
			+ SOverlay::Slot().Padding(Frame)
			[
				SNew(SVoxelItemSlot).Items(WeakItems).Container(Hotbar).Slot(static_cast<uint32>(Slot))
			]
		];
	}
	return SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SBackgroundBlur).BlurStrength(FVoxelTheme::BlurStrength)]
		+ SOverlay::Slot()[Row];
}

TAttribute<EVisibility> SVoxelHud::UnlessCovered() const
{
	const TWeakObjectPtr<ULocalPlayer> WeakPlayer = Player;
	return TAttribute<EVisibility>::CreateLambda([WeakPlayer]()
	{
		const bool bCovered = WeakPlayer.IsValid() && WeakPlayer->GetSubsystem<UVoxelScreenSubsystem>()->IsHudCovered();
		return bCovered ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
	});
}

TAttribute<EVisibility> SVoxelHud::UnlessHidden() const
{
	const TWeakObjectPtr<ULocalPlayer> WeakPlayer = Player;
	return TAttribute<EVisibility>::CreateLambda([WeakPlayer]()
	{
		const bool bHidden = WeakPlayer.IsValid() && WeakPlayer->GetSubsystem<UVoxelScreenSubsystem>()->IsHudHidden();
		return bHidden ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
	});
}

TAttribute<EVisibility> SVoxelHud::WhileAiming() const
{
	const TWeakObjectPtr<ULocalPlayer> WeakPlayer = Player;
	return TAttribute<EVisibility>::CreateLambda([WeakPlayer]()
	{
		const UVoxelScreenSubsystem* Screens = WeakPlayer.IsValid() ? WeakPlayer->GetSubsystem<UVoxelScreenSubsystem>() : nullptr;
		const bool bHidden = Screens && (Screens->IsOpen() || Screens->IsHudCovered());
		return bHidden ? EVisibility::Hidden : EVisibility::HitTestInvisible;
	});
}

#undef LOCTEXT_NAMESPACE
