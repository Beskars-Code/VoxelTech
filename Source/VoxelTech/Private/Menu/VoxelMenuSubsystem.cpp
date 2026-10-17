#include "Menu/VoxelMenuSubsystem.h"

#include "Dev/VoxelPlaytestSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Menu/VoxelMenuScreen.h"
#include "Settings/VoxelUserSettings.h"
#include "TimerManager.h"
#include "UI/VoxelScreenSubsystem.h"

bool UVoxelMenuSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelMenuSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (UVoxelPlaytestSubsystem::IsPlaytestRun())
	{
		return;
	}
	UVoxelUserSettings::Get().ApplyOptions();
	// Next frame: the player's controller has its pawn and HUD by then.
	InWorld.GetTimerManager().SetTimerForNextTick(this, &UVoxelMenuSubsystem::OpenStartMenu);
}

void UVoxelMenuSubsystem::OpenStartMenu()
{
	if (ULocalPlayer* Player = GetWorld()->GetFirstLocalPlayerFromController())
	{
		Player->GetSubsystem<UVoxelScreenSubsystem>()->Open(MakeShared<FVoxelMenuScreen>(*Player, EVoxelMenu::Start), FKey());
	}
}
