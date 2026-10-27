#include "Menu/VoxelMenuScreen.h"

#include "Chat/VoxelChatSubsystem.h"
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

	/** Asks the server for a new map of the home world with a random seed (operators); true once sent. */
	bool StartNewGame(const TWeakObjectPtr<ULocalPlayer>& Player)
	{
		UWorld* World = Player.IsValid() ? Player->GetWorld() : nullptr;
		UVoxelChatSubsystem* Chat = World ? World->GetSubsystem<UVoxelChatSubsystem>() : nullptr;
		return Chat && Chat->Send(TEXT("/newworld terra")) != 0;
	}

	TSharedRef<SWidget> Button(const TAttribute<FText>& Label, TFunction<void()> Clicked, const TAttribute<bool>& Danger = false)
	{
		return SNew(SBox)
			.WidthOverride(FVoxelTheme::Px(FVoxelTheme::MenuButtonPixels))
			[
				SNew(SVoxelTab).Label(Label).Danger(Danger).OnClicked(FSimpleDelegate::CreateLambda(MoveTemp(Clicked)))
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
			Button(Kind == EVoxelMenu::Start ? LOCTEXT("Continue", "Continue") : LOCTEXT("Resume", "Back to game"), [WeakPlayer]()
			{
				if (UVoxelScreenSubsystem* Screens = ScreensOf(WeakPlayer))
				{
					Screens->Close();
				}
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Kind == EVoxelMenu::Start ? Gap : 0.f, 0.f, 0.f)
		[
			Kind == EVoxelMenu::Start ? BuildNewGameButton() : SNullWidget::NullWidget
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

TSharedRef<SWidget> FVoxelMenuScreen::BuildNewGameButton()
{
	// It throws the current map away, so the first click only asks for a second one.
	enum class EStep : uint8 { Idle, Armed, NotConnected };
	const TWeakObjectPtr<ULocalPlayer> WeakPlayer = Player;
	const TSharedRef<EStep> Step = MakeShared<EStep>(EStep::Idle);
	const TAttribute<FText> Label = TAttribute<FText>::CreateLambda([Step]()
	{
		switch (*Step)
		{
		case EStep::Armed: return LOCTEXT("NewGameSure", "Click again: new world");
		case EStep::NotConnected: return LOCTEXT("NewGameWait", "Still connecting, try again");
		default: return LOCTEXT("NewGame", "New game");
		}
	});
	return Button(Label, [WeakPlayer, Step]()
	{
		UVoxelScreenSubsystem* Screens = ScreensOf(WeakPlayer);
		if (*Step == EStep::Idle)
		{
			*Step = EStep::Armed;
		}
		else if (Screens && StartNewGame(WeakPlayer))
		{
			Screens->Close();
		}
		else
		{
			*Step = EStep::NotConnected;
		}
	}, TAttribute<bool>::CreateLambda([Step]() { return *Step == EStep::Armed; }));
}

bool FVoxelMenuScreen::HandleKey(const FKey& Key)
{
	// The start menu stays until Play; Esc closes the game menu, as it does every screen.
	return Kind == EVoxelMenu::Start && Key == EKeys::Escape;
}

#undef LOCTEXT_NAMESPACE
