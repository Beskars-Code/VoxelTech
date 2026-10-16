#pragma once

#include "CoreMinimal.h"
#include "Effects/VoxelEffectsCore.h"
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
 * (AVoxelEffectsActor), and flickers the lights of blocks whose light flickers (a torch's).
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

	/** Plays an effect's bursts once in the block at Location (Unreal centimeters), in the colors of the
	 *  block of palette number ColorsOf (0 for none). False when the effects have not started or there is no such effect. */
	bool Play(const FString& Effect, const FVector& Location, uint16 ColorsOf = 0);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	/** Spawns the actor drawing the particles, with the effect materials; false when they are missing or the
	 *  content has no shape to draw (or more than the actor can). */
	bool SpawnActor();
	void HandleEffectSpots(const FIntPoint& Chunk, const TArray<FVoxelEffectSpot>& Spots);
	void HandleBlocksRemoved(const TArray<FVoxelRemovedBlock>& Blocks);
	/** Flickers the lights near the camera of blocks whose light flickers, as their flames do in M_VoxelGlowModel. */
	void FlickerLights(const FVector& Camera) const;
	/** The wind at the camera in blocks per second along x and z; still before the weather starts. */
	FVector2f Wind() const;
	/** Logs how many particles live, every few seconds (Verbose). */
	void ReportCount() const;

	TUniquePtr<FVoxelEffectsCore> Core;
	/** Live particles of each shape this frame. */
	TArray<uint32> Counts;
	mutable double LastReport = 0.0;

	UPROPERTY()
	TObjectPtr<AVoxelEffectsActor> Actor;
};
