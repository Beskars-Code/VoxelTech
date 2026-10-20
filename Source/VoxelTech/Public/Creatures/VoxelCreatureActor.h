#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "ModuleBindings/Types/CreatureRouteType.g.h"
#include "VoxelCreatureActor.generated.h"

class UVoxelBodyComponent;

/** How much of a creature the game draws and moves, from where the camera is. */
enum class EVoxelCreatureDetail : uint8
{
	/** Drawn and moved every frame. */
	Full,
	/** In view but far: moved 20 times a second. */
	Far,
	/** Out of view and not near: not drawn and not moved (its shadow caster stays where it stood, within 48 blocks of the camera); it only checks whether it came back. */
	Hidden,
};

/**
 * One creature the server holds (a pig, a frog), with the animated body of its creature file in its own variant and
 * colors. Every frame it stands where its route (the server's creature_route row) puts it now, through the same
 * function the server reads its position with, and its animation plays what the route says it does: walking, hops,
 * flight, sitting, eating, looking at a player, a bite. It flashes red when hurt and tips over when it dies.
 * Out of view and not near, it is hidden and stops moving; far away in view, it moves less often (EVoxelCreatureDetail).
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

	/** Takes its route row, in a world of type WorldType; a row that changed sets it off on the new route. */
	void Follow(const FCreatureRouteType& Row, const FString& WorldType);

	/** Its hitbox now, in Unreal units; empty before its body is built. */
	FBox GetHitbox() const;
	uint64 GetCreatureId() const { return CreatureId; }
	/** Whether it is dying: players cannot hit it any more. */
	bool IsDying() const { return Row.Dying; }

	virtual void Tick(float DeltaSeconds) override;

private:
	/** Where it is on its route now, and what that shows its body. */
	FVoxelCreatureState Observe(const FVoxelGameplayCore& Core, const FVoxelRouteSample& Sample) const;
	/** How much of it to draw and move, standing at Drawn, seen from the local player's camera. */
	EVoxelCreatureDetail DetailNow(const FVoxelGameplayCore& Core) const;
	void SetDetail(EVoxelCreatureDetail InDetail);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UVoxelBodyComponent> Body;

	const FVoxelGameplayCore* ShownCore = nullptr;
	uint32 Entity = 0;
	uint64 CreatureId = 0;
	FCreatureRouteType Row;
	FVoxelRoute Route;
	FString WorldType;
	bool bHasRoute = false;
	/** A new route came: the next frame works out the correction. */
	bool bRestarted = false;
	bool bDrawn = false;
	/** Where the old route had it minus where the new one starts, in blocks; it fades, so a new route never jumps. */
	FVector Correction = FVector::ZeroVector;
	/** The last position it was drawn at, in blocks. */
	FVector Drawn = FVector::ZeroVector;
	/** Seconds left of its bite's swing, and since it died. */
	float BiteLeft = 0.f;
	float DeadFor = 0.f;
	EVoxelCreatureDetail Detail = EVoxelCreatureDetail::Full;
};
