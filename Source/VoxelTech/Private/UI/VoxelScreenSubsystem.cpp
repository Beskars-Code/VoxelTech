#include "UI/VoxelScreenSubsystem.h"

#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "UI/VoxelScreen.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SCompoundWidget.h"

namespace
{
	DECLARE_DELEGATE_RetVal_OneParam(bool, FOnVoxelScreenKey, const FKey&);

	/** Draws above the game's own widgets. */
	constexpr int32 ScreenLayer = 10;

	/** Fills the viewport, centers the framed screen, and closes it on Esc or its close key. */
	class SVoxelScreenHost : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVoxelScreenHost) {}
			SLATE_ARGUMENT(FKey, CloseKey)
			SLATE_ARGUMENT(EHorizontalAlignment, Placement)
			SLATE_ARGUMENT(EVerticalAlignment, VerticalPlacement)
			SLATE_EVENT(FSimpleDelegate, OnClose)
			SLATE_EVENT(FOnVoxelScreenKey, OnKey)
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			CloseKey = InArgs._CloseKey;
			OnClose = InArgs._OnClose;
			OnKey = InArgs._OnKey;
			// A screen at a side keeps off the window's edge; a centered one needs no margin, and one that fills the window keeps its own.
			const bool bAtSide = InArgs._Placement == HAlign_Left || InArgs._Placement == HAlign_Right;
			const bool bAtTopOrBottom = InArgs._VerticalPlacement == VAlign_Top || InArgs._VerticalPlacement == VAlign_Bottom;
			const float Margin = bAtSide ? FVoxelTheme::Px(FVoxelTheme::SideMarginPixels) : 0.f;
			const float VerticalMargin = bAtTopOrBottom ? FVoxelTheme::Px(FVoxelTheme::SideMarginPixels) : 0.f;
			ChildSlot.HAlign(InArgs._Placement).VAlign(InArgs._VerticalPlacement).Padding(Margin, VerticalMargin)[InArgs._Content.Widget];
		}

		virtual bool SupportsKeyboardFocus() const override { return true; }

		/** A click anywhere outside a slot keeps the keyboard here, so Esc and the close key still work. */
		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			return FReply::Handled().SetUserFocus(SharedThis(this));
		}

		virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
		{
			if (InKeyEvent.IsRepeat())
			{
				return FReply::Handled();
			}
			// A text box with the keyboard lets plain letters through: they are typing, not commands.
			if (HasKeyboardFocus() && OnKey.IsBound() && OnKey.Execute(InKeyEvent.GetKey()))
			{
				return FReply::Handled();
			}
			if (IsCloseKey(InKeyEvent.GetKey()))
			{
				OnClose.ExecuteIfBound();
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

	private:
		bool IsCloseKey(const FKey& Key) const
		{
			return Key == EKeys::Escape || (CloseKey.IsValid() && Key == CloseKey);
		}

		FKey CloseKey;
		FSimpleDelegate OnClose;
		FOnVoxelScreenKey OnKey;
	};
}

void UVoxelScreenSubsystem::Open(const TSharedRef<FVoxelScreen>& Screen, const FKey& CloseKey)
{
	Close();
	ULocalPlayer* Player = GetLocalPlayer();
	APlayerController* Controller = Player ? Player->GetPlayerController(Player->GetWorld()) : nullptr;
	if (!Controller || !Player->ViewportClient)
	{
		return;
	}
	Current = Screen;
	const TSharedRef<SWidget> Content = Screen->BuildContent();
	TSharedRef<SWidget> NewHost = SNew(SVoxelScreenHost)
		.CloseKey(CloseKey)
		.Placement(Screen->GetPlacement())
		.VerticalPlacement(Screen->GetVerticalPlacement())
		.OnClose(FSimpleDelegate::CreateUObject(this, &UVoxelScreenSubsystem::Close))
		.OnKey(FOnVoxelScreenKey::CreateSP(Screen, &FVoxelScreen::HandleKey))
		[
			Screen->IsFramed() ? StaticCastSharedRef<SWidget>(SNew(SVoxelPanel).Title(Screen->GetTitle())[Content]) : Content
		];
	Host = NewHost;
	Player->ViewportClient->AddViewportWidgetContent(NewHost, ScreenLayer);
	FInputModeUIOnly InputMode;
	const TSharedPtr<SWidget> Focus = Screen->GetFocusTarget();
	InputMode.SetWidgetToFocus(Focus ? Focus : TSharedPtr<SWidget>(NewHost));
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	Controller->SetInputMode(InputMode);
	Controller->SetShowMouseCursor(true);
	Screen->OnOpened(*Controller);
}

void UVoxelScreenSubsystem::Close()
{
	if (!Current)
	{
		return;
	}
	const TSharedPtr<FVoxelScreen> Closing = Current;
	Current.Reset();
	ULocalPlayer* Player = GetLocalPlayer();
	RemoveHost(Player);
	if (APlayerController* Controller = Player ? Player->GetPlayerController(Player->GetWorld()) : nullptr)
	{
		Controller->SetInputMode(FInputModeGameOnly());
		Controller->SetShowMouseCursor(false);
		Closing->OnClosed(*Controller);
	}
}

void UVoxelScreenSubsystem::RemoveHost(ULocalPlayer* Player)
{
	// A stack still being dragged would otherwise drop onto slots that are gone.
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().CancelDragDrop();
	}
	if (Player && Player->ViewportClient && Host)
	{
		Player->ViewportClient->RemoveViewportWidgetContent(Host.ToSharedRef());
	}
	Host.Reset();
}

void UVoxelScreenSubsystem::Deinitialize()
{
	Close();
	Super::Deinitialize();
}

bool UVoxelScreenSubsystem::IsHudCovered() const
{
	return Current && Current->CoversHud();
}
