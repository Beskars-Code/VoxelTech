#include "Chat/VoxelChatScreen.h"

#include "Chat/SVoxelChatBox.h"
#include "Chat/VoxelChatSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/Input/SEditableTextBox.h"

#define LOCTEXT_NAMESPACE "VoxelChat"

FVoxelChatScreen::FVoxelChatScreen(UWorld& InWorld, ULocalPlayer& InPlayer, const FString& InStart)
	: World(&InWorld), Chat(InWorld.GetSubsystem<UVoxelChatSubsystem>()), Player(&InPlayer), Start(InStart)
{
}

FText FVoxelChatScreen::GetTitle() const
{
	return LOCTEXT("Title", "Chat");
}

TSharedPtr<SWidget> FVoxelChatScreen::GetFocusTarget() const
{
	return TextBox;
}

TSharedRef<SWidget> FVoxelChatScreen::BuildContent()
{
	return SNew(SVoxelChatBox)
		.World(World)
		.Player(Player)
		.Open(true)
		.Input()
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Inset)
			[
				SAssignNew(TextBox, SEditableTextBox)
				.Text(FText::FromString(Start))
				.Style(&FVoxelTheme::InputStyle())
				.HintText(LOCTEXT("Hint", "Say something, or type / for commands"))
				.OnTextCommitted_Lambda([WeakSelf = TWeakPtr<FVoxelScreen>(AsShared())](const FText& Text, ETextCommit::Type How)
				{
					if (const TSharedPtr<FVoxelScreen> Self = WeakSelf.Pin())
					{
						StaticCastSharedPtr<FVoxelChatScreen>(Self)->Commit(Text, How);
					}
				})
			]
		];
}

void FVoxelChatScreen::Commit(const FText& Text, ETextCommit::Type How)
{
	if (How != ETextCommit::OnEnter)
	{
		return;
	}
	const FString Line = Text.ToString().TrimStartAndEnd();
	if (UVoxelChatSubsystem* ChatSubsystem = Chat.Get(); ChatSubsystem && !Line.IsEmpty() && Line != TEXT("/"))
	{
		ChatSubsystem->Send(Line);
	}
	if (ULocalPlayer* LocalPlayer = Player.Get())
	{
		LocalPlayer->GetSubsystem<UVoxelScreenSubsystem>()->Close();
	}
}

#undef LOCTEXT_NAMESPACE
