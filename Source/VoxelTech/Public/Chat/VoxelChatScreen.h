#pragma once

#include "CoreMinimal.h"
#include "UI/VoxelScreen.h"

class SEditableTextBox;
class ULocalPlayer;
class UVoxelChatSubsystem;

/**
 * Typing in chat: the chat box (SVoxelChatBox) opened in the bottom-left corner,
 * its history above a text box, over the running game. Enter sends the line (a message, or a command starting with
 * '/') and closes the chat; Esc closes it without sending.
 */
class VOXELTECH_API FVoxelChatScreen : public FVoxelScreen
{
public:
	/** Start is what the text box starts with, such as "/" when opened with the slash key. */
	FVoxelChatScreen(UWorld& InWorld, ULocalPlayer& InPlayer, const FString& InStart);

	virtual FText GetTitle() const override;
	virtual EHorizontalAlignment GetPlacement() const override { return HAlign_Left; }
	virtual EVerticalAlignment GetVerticalPlacement() const override { return VAlign_Bottom; }
	virtual bool IsFramed() const override { return false; }
	virtual TSharedPtr<SWidget> GetFocusTarget() const override;
	virtual TSharedRef<SWidget> BuildContent() override;

private:
	void Commit(const FText& Text, ETextCommit::Type How);

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelChatSubsystem> Chat;
	TWeakObjectPtr<ULocalPlayer> Player;
	FString Start;
	TSharedPtr<SEditableTextBox> TextBox;
};
