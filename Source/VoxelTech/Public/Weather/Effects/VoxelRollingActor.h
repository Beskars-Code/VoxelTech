#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoxelRollingActor.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/**
 * A model rolling and hopping along the ground with the wind (a tumbleweed). Follows the
 * top of the loaded blocks, bounces back from walls, and shrinks away when its time is up
 * or it leaves the loaded ground.
 */
UCLASS()
class VOXELTECH_API AVoxelRollingActor : public AActor
{
	GENERATED_BODY()

public:
	AVoxelRollingActor();

	void Start(UStaticMesh* Mesh, float InScale, float InLifetime);

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	TObjectPtr<USceneComponent> Spin;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Model;

	FVector Velocity = FVector::ZeroVector;
	FQuat Turned = FQuat::Identity;
	double Ground = 0.0;
	float Radius = 50.f;
	float Scale = 1.f;
	float Age = 0.f;
	float Lifetime = 20.f;
	float Travelled = 0.f;
	float HopHeight = 40.f;
};
