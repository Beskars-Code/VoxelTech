#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelCreatureActor.generated.h"

class FVoxelGameplayCore;
class UVoxelBodyComponent;

/**
 * One creature the server holds (a pig, a frog), drawn where its row says, facing its yaw, with the animated body of
 * its creature file in its own variant and colors. It stands still: the server does not move creatures yet, so its
 * animation idles (breathing, ears and tail).
 */
UCLASS()
class VOXELTECH_API AVoxelCreatureActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelCreatureActor();

	/** Builds its body: creature Entity wearing the wearables in Look, numbered Seed (its rhythm and varying colors). */
	void Show(const FVoxelGameplayCore& Core, uint32 Entity, const TArray<FString>& Look, uint32 Seed);

	/** The core its body was built from, so a new core rebuilds it. */
	const FVoxelGameplayCore* GetShownCore() const { return ShownCore; }

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UVoxelBodyComponent> Body;

	const FVoxelGameplayCore* ShownCore = nullptr;
};
