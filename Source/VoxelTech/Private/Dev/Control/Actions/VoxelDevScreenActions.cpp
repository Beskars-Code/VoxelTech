#include "Dev/Control/VoxelDevActions.h"

#include "Building/VoxelBuildingComponent.h"
#include "Chat/VoxelChatScreen.h"
#include "Dev/VoxelDevStage.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Inventory/VoxelInventoryScreen.h"
#include "Player/VoxelCharacter.h"
#include "UI/VoxelScreenSubsystem.h"

namespace
{
	/** Opens a screen as its key does (inventory, chat), or closes the open one; Recipe shows an item's recipes in the inventory. */
	FVoxelDevOutcome ShowScreen(FVoxelDevSession& Session, const FString& Screen, const FString& Recipe)
	{
		const APlayerController* Player = Session.World->GetFirstPlayerController();
		ULocalPlayer* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
		const AVoxelCharacter* Character = VoxelDevStage::FindCharacter(*Session.World);
		if (!LocalPlayer || !Character) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
		UVoxelScreenSubsystem* Screens = LocalPlayer->GetSubsystem<UVoxelScreenSubsystem>();
		if (Screens->IsOpen()) { Screens->Close(); }
		if (Screen == TEXT("close")) { return FVoxelDevOutcome::Ok(); }
		if (Screen == TEXT("chat"))
		{
			Screens->Open(MakeShared<FVoxelChatScreen>(*Session.World, *LocalPlayer, FString()), FKey());
			return FVoxelDevOutcome::Ok();
		}
		const TSharedRef<FVoxelInventoryScreen> Inventory = MakeShared<FVoxelInventoryScreen>(*Session.World, Character->FindComponentByClass<UVoxelBuildingComponent>());
		Screens->Open(Inventory, EKeys::Tab);
		if (!Recipe.IsEmpty()) { Inventory->ShowRecipes(Recipe); }
		return FVoxelDevOutcome::Ok();
	}
}

void AddScreenActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("screen"), TEXT("inventory | chat | close"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		if (Arguments != TEXT("inventory") && Arguments != TEXT("chat") && Arguments != TEXT("close")) { return nullptr; }
		return MakeUnique<FVoxelDevInstantAction>([Arguments](FVoxelDevSession& Session) { return ShowScreen(Session, Arguments, FString()); });
	});
	Actions.Add(TEXT("recipe"), TEXT("<item id> (opens the inventory on that item's recipes)"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		if (Arguments.IsEmpty()) { return nullptr; }
		return MakeUnique<FVoxelDevInstantAction>([Arguments](FVoxelDevSession& Session) { return ShowScreen(Session, TEXT("inventory"), Arguments); });
	});
}
