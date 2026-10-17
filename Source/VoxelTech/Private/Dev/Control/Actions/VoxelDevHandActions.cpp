#include "Dev/Control/VoxelDevActions.h"

#include "Building/VoxelBuildingComponent.h"
#include "Dev/VoxelDevStage.h"
#include "Engine/World.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Player/VoxelCharacter.h"

namespace
{
	UVoxelBuildingComponent* FindBuilding(const UWorld& World)
	{
		const AVoxelCharacter* Character = VoxelDevStage::FindCharacter(World);
		return Character ? Character->FindComponentByClass<UVoxelBuildingComponent>() : nullptr;
	}

	/** Holds the place or break button, as the mouse does, aimed where the player looks. */
	TFunction<void(FVoxelDevSession&)> Press(bool bPlace, bool bHeld)
	{
		return [bPlace, bHeld](FVoxelDevSession& Session)
		{
			UVoxelBuildingComponent* Building = FindBuilding(*Session.World);
			if (!Building) { return; }
			bPlace ? Building->SetPlaceHeld(bHeld) : Building->SetBreakHeld(bHeld);
		};
	}
}

void AddHandActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("use"), TEXT("place | break [seconds] (holds the button, a click by default; aim with look first)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			FString Button, Rest;
			if (!Arguments.Split(TEXT(" "), &Button, &Rest)) { Button = Arguments; }
			Rest.TrimStartAndEndInline();
			if ((Button != TEXT("place") && Button != TEXT("break")) || (!Rest.IsEmpty() && !Rest.IsNumeric())) { return nullptr; }
			const bool bPlace = Button == TEXT("place");
			const float Seconds = Rest.IsEmpty() ? 0.1f : FCString::Atof(*Rest);
			return MakeUnique<FVoxelDevTimedAction>(Seconds, Press(bPlace, true), Press(bPlace, false));
		});
	Actions.Add(TEXT("slot"), TEXT("<0-8> (selects a hotbar slot)"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		if (!Arguments.IsNumeric()) { return nullptr; }
		const int32 Slot = FCString::Atoi(*Arguments);
		return MakeUnique<FVoxelDevInstantAction>([Slot](FVoxelDevSession& Session)
		{
			UVoxelBuildingComponent* Building = FindBuilding(*Session.World);
			if (!Building) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
			Building->SelectSlot(Slot);
			return FVoxelDevOutcome::Ok();
		});
	});
	Actions.Add(TEXT("take"), TEXT("<item id> (creative: a stack into the selected hotbar slot)"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		if (Arguments.IsEmpty()) { return nullptr; }
		return MakeUnique<FVoxelDevInstantAction>([Arguments](FVoxelDevSession& Session)
		{
			const UVoxelBuildingComponent* Building = FindBuilding(*Session.World);
			if (!Building) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
			Session.World->GetSubsystem<UVoxelItemsSubsystem>()->CreativeTake(Arguments, Building->GetSelectedSlot());
			return FVoxelDevOutcome::Ok(TEXT("asked the server"));
		});
	});
}
