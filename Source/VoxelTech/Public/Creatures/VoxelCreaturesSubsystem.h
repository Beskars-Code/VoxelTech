#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelCreaturesSubsystem.generated.h"

class AVoxelCreatureActor;

/**
 * Shows the creatures of the server's `creature` table that live in the player's world, one AVoxelCreatureActor
 * each: spawned when a row appears, removed when it goes, rebuilt when the definitions (the gameplay core) change.
 * It checks the table a few times a second rather than on each row event, so a world change or a late core needs
 * nothing special.
 */
UCLASS()
class VOXELTECH_API UVoxelCreaturesSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** Brings the actors in line with the table's rows for the current world. */
	void Sync();

	UPROPERTY()
	TMap<uint64, TObjectPtr<AVoxelCreatureActor>> Actors;

	float SinceSync = 0.f;
};
