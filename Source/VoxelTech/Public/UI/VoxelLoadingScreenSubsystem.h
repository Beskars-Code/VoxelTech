#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelLoadingScreenSubsystem.generated.h"

class SWidget;

/**
 * Covers the game while the world first loads: the game's name, what is
 * happening (connecting, loading the world with a progress bar, or why it is
 * stuck), then fades out once the player stands at spawn. Reads the terrain's
 * load state each frame; it never changes the game.
 */
UCLASS()
class VOXELTECH_API UVoxelLoadingScreenSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Remove();

	TSharedPtr<SWidget> Overlay;
};
