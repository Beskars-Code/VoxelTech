#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelMenuSubsystem.generated.h"

/**
 * Opens the start menu when the game starts, over the world as it connects and loads (FVoxelMenuScreen), and applies
 * the saved game options, which the editor's Play does not do by itself. A playtest run gets neither: it plays on its own.
 */
UCLASS()
class VOXELTECH_API UVoxelMenuSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void OpenStartMenu();
};
