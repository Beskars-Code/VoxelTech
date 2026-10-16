#include "Hud/SVoxelHud.h"

#include "Building/VoxelBuildingComponent.h"
#include "Chat/SVoxelChatBox.h"
#include "Crafting/SVoxelCraftQueue.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Player/VoxelCharacter.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelItemSlot.h"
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
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			BuildCrosshair()
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::SlotPixels) * 3.f)
		[
			BuildWaitingMessage()
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FVoxelTheme::Px(FVoxelTheme::SideMarginPixels))
		[
			SNew(SVoxelChatBox).World(World).Player(Player)
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, Gap)
		[
			// The craft queue rides on the hotbar; the inventory shows both itself (its belt and its Queue panel) while it is open.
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
	const float Arm = FVoxelTheme::Px(FVoxelTheme::CrosshairPixels);
	const float Line = FVoxelTheme::Px(FVoxelTheme::CrosshairLinePixels);
	const TWeakObjectPtr<UVoxelBuildingComponent> WeakBuilding = Building;
	const TWeakObjectPtr<ULocalPlayer> WeakPlayer = Player;
	// Aiming means nothing while a screen has the pointer.
	return SNew(SVerticalBox)
		.Visibility_Lambda([WeakPlayer]()
		{
			const bool bScreenOpen = WeakPlayer.IsValid() && WeakPlayer->GetSubsystem<UVoxelScreenSubsystem>()->IsOpen();
			return bScreenOpen ? EVisibility::Hidden : EVisibility::HitTestInvisible;
		})
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(Arm).HeightOverride(Line)[SNew(SImage).Image(White()).ColorAndOpacity(FVoxelTheme::Crosshair())]
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(Line).HeightOverride(Arm)[SNew(SImage).Image(White()).ColorAndOpacity(FVoxelTheme::Crosshair())]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels), 0.f, 0.f)
		[
			SNew(SBox)
			.HeightOverride(Line * 2.f)
			.WidthOverride_Lambda([WeakBuilding]()
			{
				const float Progress = WeakBuilding.IsValid() ? WeakBuilding->GetBreakProgress() : 0.f;
				return FOptionalSize(FVoxelTheme::Px(FVoxelTheme::ProgressWidthPixels) * Progress);
			})
			[
				SNew(SImage).Image(White()).ColorAndOpacity(FVoxelTheme::ProgressBar())
			]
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

#undef LOCTEXT_NAMESPACE
