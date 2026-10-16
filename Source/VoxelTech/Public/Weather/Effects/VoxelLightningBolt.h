#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelLightningBolt.generated.h"

class UMaterialInstanceDynamic;
class UPointLightComponent;
class UProceduralMeshComponent;

/** One return stroke: when it starts (seconds after the strike) and how bright it peaks (0 to 1). */
struct FVoxelLightningStroke
{
	float Start = 0.f;
	float Peak = 1.f;
};

/**
 * One lightning strike at the actor's location: a dim leader grows down from the cloud, then one to
 * four return strokes light the channel (its forks only on the first), the ground and the sky, and
 * the channel fades. The seed picks the shape and the strokes, so the same seed gives the same strike.
 */
UCLASS()
class VOXELTECH_API AVoxelLightningBolt : public AActor
{
	GENERATED_BODY()

public:
	AVoxelLightningBolt();

	/** Builds the strike from Seed, facing Camera, and starts it Late seconds in (0 unless a hitch delayed it). */
	void Strike(uint64 Seed, const FLinearColor& Color, const FVector& Camera, float Late);

	virtual void Tick(float DeltaSeconds) override;

private:
	void PlanStrokes(FRandomStream& Random);
	/** How brightly the channel shines Time seconds after the strike, from 0 to 1. */
	float LightAt(float Time) const;
	/** Sets the material for this moment: the channel's glow, how far the leader has grown, how lit the forks are. */
	void ShowChannel(float Brightness);

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Bolt;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;

	/** Seconds the leader takes to reach the ground. */
	float Leader = 0.f;
	TArray<FVoxelLightningStroke> Strokes;
	/** How much this strike lights the sky, less the farther it is from the camera. */
	float FlashStrength = 0.f;
	float Age = 0.f;
};
