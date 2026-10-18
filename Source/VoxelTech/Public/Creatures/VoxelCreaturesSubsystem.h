#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelCreaturesSubsystem.generated.h"

class AVoxelCreatureActor;

/**
 * Shows the creatures of the server's `creature` table that live in the player's world, one AVoxelCreatureActor
 * each: spawned when a row appears, removed when it goes, rebuilt when the definitions (the gameplay core) change.
 * It checks the table a few times a second rather than on each row event, so a world change or a late core needs
 * nothing special; every frame it hands each actor its `creature_route` row, so a creature reacts at once.
 */
UCLASS()
class VOXELTECH_API UVoxelCreaturesSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** The nearest creature the line from From along Direction (a unit vector) hits within Reach, all in Unreal
	 *  units, and how far along the line it is hit; null when none. Dying creatures are skipped. */
	AVoxelCreatureActor* FindAimed(const FVector& From, const FVector& Direction, double Reach, double& OutDistance) const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** Brings the actors in line with the table's rows for the current world. */
	void Sync();
	/** Hands each actor its route row. */
	void FollowRoutes();

	UPROPERTY()
	TMap<uint64, TObjectPtr<AVoxelCreatureActor>> Actors;

	float SinceSync = 0.f;
};
