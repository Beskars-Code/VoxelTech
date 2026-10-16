#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "Weather/VoxelWeatherCore.h"
#include "VoxelPrecipitationComponent.generated.h"

class UMaterialInstanceDynamic;
class UTexture;

/**
 * One precipitation kind (rain, snow, dust) around the camera: many small quads that
 * M_VoxelPrecipitation's vertex shader moves through a box centered on the camera with
 * the kind's velocity and the wind. Only the share the weather calls for shows, and
 * none below a roof (the shelter map). The component sits on the camera.
 */
UCLASS()
class VOXELTECH_API UVoxelPrecipitationComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	UVoxelPrecipitationComponent(const FObjectInitializer& ObjectInitializer);

	void Setup(const FVoxelPrecipitationLook& InLook, UMaterialInterface* Material);

	/** Amount from 0 to 1, wind in km/h, brightness of the sky's light on it. Shelter's area is relative to the camera. */
	void Show(float Amount, const FVector2f& Wind, const FVector& Camera, float Brightness, UTexture* Shelter, const FVector4f& ShelterArea);

private:
	FVoxelPrecipitationLook Look;
	/** Particles the box holds at full strength, from the kind's density. */
	float FullCount = 0.f;
	/** Where the box's pattern has drifted, in centimeters, kept small by wrapping. */
	FVector3d Drift = FVector3d::ZeroVector;
	double LastShown = -1.0;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;
};
