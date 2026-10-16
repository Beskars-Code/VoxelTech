#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "VoxelGameMode.generated.h"

/** The game's rules for now: every player is an AVoxelCharacter. Set as the default game mode in DefaultEngine.ini. */
UCLASS()
class VOXELTECH_API AVoxelGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AVoxelGameMode();
};
