#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelLightingSubsystem.generated.h"

class FVoxelLightWorld;
class UVoxelTerrainSubsystem;
struct FVoxelLightParams;

/**
 * Feeds the voxel lighting (Source/VoxelLightRendering, which lights every opaque surface in place of Unreal's lights)
 * from the game: how each palette number takes light once the terrain core exists, the sections and sky tops around
 * the camera as they change, the tops of the far land far terrain draws (UVoxelHorizonSubsystem) and the planet it is
 * bent around, the creature bodies near the camera as shadow casters, and the sky's light, which AVoxelSkyActor works
 * out and hands over every frame.
 */
UCLASS()
class VOXELTECH_API UVoxelLightingSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** The sky's light this frame (AVoxelSkyActor, the one owner of the sun, the moon and the sky's light). */
	void SetLightParams(const FVoxelLightParams& Params);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void HandleCoreReady();
	void HandleColumnsChanged(const FIntRect& Columns);
	/** Where the camera is (Unreal centimeters); unset before there is a player. */
	TOptional<FVector> CameraLocation() const;
	/** Hands the lighting this frame's creature parts near the camera as shadow casters. */
	void GatherCasters(const FVector& Camera);

	TSharedPtr<FVoxelLightWorld> Light;
	TWeakObjectPtr<UVoxelTerrainSubsystem> Terrain;
};
