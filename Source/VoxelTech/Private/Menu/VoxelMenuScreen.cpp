#include "Menu/VoxelMenuScreen.h"

#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Settings/VoxelSettingsScreen.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Controls/SVoxelTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "VoxelMenu"

namespace
{
	UVoxelScreenSubsystem* ScreensOf(const TWeakObjectPtr<ULocalPlayer>& Player)
	{
		return Player.IsValid() ? Player->GetSubsystem<UVoxelScreenSubsystem>() : nullptr;
	}

	void Quit(const TWeakObjectPtr<ULocalPlayer>& Player)
	{
		UWorld* World = Player.IsValid() ? Player->GetWorld() : nullptr;
		if (World)
		{
			UKismetSystemLibrary::QuitGame(World, Player->GetPlayerController(World), EQuitPreference::Quit, false);
		}
	}

	TSharedRef<SWidget> Button(const FText& Label, TFunction<void()> Clicked)
	{
		return SNew(SBox)
			.WidthOverride(FVoxelTheme::Px(FVoxelTheme::MenuButtonPixels))
			[
				SNew(SVoxelTab).Label(Label).OnClicked(FSimpleDelegate::CreateLambda(MoveTemp(Clicked)))
			];
	}
}

FVoxelMenuScreen::FVoxelMenuScreen(ULocalPlayer& InPlayer, EVoxelMenu InKind)
	: Player(&InPlayer)
	, Kind(InKind)
{
}

FText FVoxelMenuScreen::GetTitle() const
{
	return Kind == EVoxelMenu::Start ? LOCTEXT("StartTitle", "VoxelTech") : LOCTEXT("GameTitle", "Game menu");
}

TSharedRef<SWidget> FVoxelMenuScreen::BuildContent()
{
	const TWeakObjectPtr<ULocalPlayer> WeakPlayer = Player;
	const TWeakPtr<FVoxelScreen> Self = AsShared();
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			Button(Kind == EVoxelMenu::Start ? LOCTEXT("Play", "Play") : LOCTEXT("Resume", "Back to game"), [WeakPlayer]()
			{
				if (UVoxelScreenSubsystem* Screens = ScreensOf(WeakPlayer))
				{
					Screens->Close();
				}
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Gap, 0.f, 0.f)
		[
			Button(LOCTEXT("Settings", "Settings"), [WeakPlayer, Self]()
			{
				UVoxelScreenSubsystem* Screens = ScreensOf(WeakPlayer);
				const TSharedPtr<FVoxelScreen> Menu = Self.Pin();
				if (Screens && Menu)
				{
					Screens->Open(MakeShared<FVoxelSettingsScreen>(*WeakPlayer, Menu.ToSharedRef()), FKey());
				}
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Gap, 0.f, 0.f)
		[
			Button(LOCTEXT("Quit", "Quit game"), [WeakPlayer]() { Quit(WeakPlayer); })
		];
}

bool FVoxelMenuScreen::HandleKey(const FKey& Key)
{
	// The start menu stays until Play; Esc closes the game menu, as it does every screen.
	return Kind == EVoxelMenu::Start && Key == EKeys::Escape;
}

#undef LOCTEXT_NAMESPACE
