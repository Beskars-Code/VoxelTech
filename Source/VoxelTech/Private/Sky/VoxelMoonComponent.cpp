#include "Sky/VoxelMoonComponent.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sky/VoxelSkyCore.h"

namespace
{
	/** How far away moons sit, in centimeters: far past every cloud, where CelestialVault puts its moon. */
	constexpr double MoonDistance = 3.8e10;
	/** The plane mesh is 100 units across. */
	constexpr double PlaneWidth = 100.0;
	/** The side of the plane (along its Y axis) the moon material lights while the moon waxes. */
	constexpr double WaxingLitSide = -1.0;
}

UVoxelMoonComponent::UVoxelMoonComponent()
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	SetAffectDynamicIndirectLighting(false);
	SetCanEverAffectNavigation(false);
	bVisibleInRayTracing = false;
}

bool UVoxelMoonComponent::Setup()
{
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/CelestialVault/Meshes/SM_Plane_FacingX.SM_Plane_FacingX"));
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/CelestialVault/Materials/MI_Moon.MI_Moon"));
	if (!Plane || !Base) { return false; }
	SetStaticMesh(Plane);
	Material = UMaterialInstanceDynamic::Create(Base, this);
	SetMaterial(0, Material);
	return true;
}

void UVoxelMoonComponent::Show(const FVoxelMoonNow& Moon, const FVector& Sun, const FVector& Camera)
{
	// The plane faces the camera along its X axis; turn the side its material lights toward the sun.
	FVector SunAcross = Sun - Moon.Direction * FVector::DotProduct(Sun, Moon.Direction);
	if (!SunAcross.Normalize()) { SunAcross = FVector::CrossProduct(Moon.Direction, FVector::ForwardVector).GetSafeNormal(); }
	const double LitSide = Moon.Age < 0.5f ? WaxingLitSide : -WaxingLitSide;
	const FRotator Facing = FRotationMatrix::MakeFromXY(-Moon.Direction, SunAcross * LitSide).Rotator();
	SetWorldLocationAndRotation(Camera + Moon.Direction * MoonDistance, Facing);
	SetWorldScale3D(FVector(2.0 * MoonDistance * FMath::Tan(FMath::DegreesToRadians(Moon.Size) / 2.0) / PlaneWidth));
	Material->SetScalarParameterValue(TEXT("MoonAge"), Moon.Age);
}
