#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;
class ULocalPlayer;
class UWorld;
struct FVoxelChatLine;

/**
 * The chat: one fixed glass rectangle in the bottom-left corner, each line with
 * the speaker's head and name. Closed (in the HUD) it shows the recent lines,
 * fading after a few seconds; open (the chat screen) it shows the history,
 * scrolled to the newest, with the text box below.
 */
class VOXELTECH_API SVoxelChatBox : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelChatBox) : _Open(false) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<ULocalPlayer>, Player)
		SLATE_ARGUMENT(bool, Open)
		/** Below the lines while open: the text box. */
		SLATE_NAMED_SLOT(FArguments, Input)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	TSharedRef<SWidget> MakeLines();
	TSharedRef<SWidget> MakeRow(int32 FromEnd) const;
	/** The line FromEnd lines above the newest, when it shows: any line while open, recent ones while closed. */
	const FVoxelChatLine* LineAt(int32 FromEnd) const;
	bool IsRecent(const FVoxelChatLine& Line) const;
	/** 1 while open; while closed, fading over a line's last second, and 0 while a screen is open. */
	float Opacity(int32 FromEnd) const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ULocalPlayer> Player;
	bool bOpen = false;
	TSharedPtr<SScrollBox> Scroll;
	/** Chat lines the last frame knew of, to notice a new one. */
	int32 LinesSeen = 0;
};
