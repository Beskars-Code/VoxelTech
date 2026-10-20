#pragma once

#include "CoreMinimal.h"
#include "Effects/VoxelEffectsCore.h"
#include "Liquids/VoxelLiquidSources.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelEffectsSubsystem.generated.h"

class AVoxelEffectsActor;
struct FVoxelEffectSpot;
struct FVoxelRemovedBlock;

/**
 * Plays the visual effects of definitions/effects (crates/effects): blocks near the camera play their
 * ambient effects on and on (a torch's flame and smoke, leaves falling), a block that disappears plays
 * its break effect once (debris), and Play runs any effect once where asked (later: items, spells,
 * attacks). Every frame it moves the particles through the wind at the camera and draws them
 * (AVoxelEffectsActor).
 * Only for show: it never changes the world, and each player sees their own random particles.
 */
UCLASS()
class VOXELTECH_API UVoxelEffectsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Plays an effect's bursts once at Location (Unreal centimeters), in the colors of the
	 *  block of palette number ColorsOf (0 for none). False when the effects have not started or there is no such effect. */
	bool Play(const FString& Effect, const FVector& Location, uint16 ColorsOf = 0);
	/** Plays a fluid's contact burst at its actual surface, in world blocks (x, height, z). */
	bool FluidContact(uint16 Number, const FVector& Surface);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	/** Spawns the actor drawing the particles, with the effect materials; false when they are missing or the
	 *  content has no shape to draw (or more than the actor can). */
	bool SpawnActor();
	void HandleEffectSpots(const FIntPoint& Chunk, const TArray<FVoxelEffectSpot>& Spots);
	void HandleColumnsChanged(const FIntRect& Changed);
	void HandleBlocksRemoved(const TArray<FVoxelRemovedBlock>& Blocks);
	/** The wind at the camera in blocks per second along x and z; still before the weather starts. */
	FVector2f Wind() const;
	/** Logs how many particles live, every few seconds (Verbose). */
	void ReportCount() const;

	TUniquePtr<FVoxelEffectsCore> Core;
	FVoxelLiquidSources LiquidSources;
	/** Live particles of each shape this frame. */
	TArray<uint32> Counts;
	mutable double LastReport = 0.0;

	UPROPERTY()
	TObjectPtr<AVoxelEffectsActor> Actor;
};
