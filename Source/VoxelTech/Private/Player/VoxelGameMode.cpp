#include "Player/VoxelGameMode.h"

#include "Player/VoxelCharacter.h"

AVoxelGameMode::AVoxelGameMode()
{
	DefaultPawnClass = AVoxelCharacter::StaticClass();
}
