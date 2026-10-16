#include "Sky/VoxelStarsComponent.h"

#include "CelestialInputDataTypes.h"
#include "CelestialMaths.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelSky, Log, All);

namespace
{
	/** Stars fainter than this magnitude are left out: 6 is about the faintest an eye can see. */
	constexpr double FaintestMagnitude = 6.0;
	/** How far out on the vault mesh (radius 100) the stars sit, as CelestialVault places them. */
	constexpr double VaultRadius = 99.0;
	/** Red, green, blue and magnitude, which the star material reads per star. */
	constexpr int32 StarData = 4;
}

UVoxelStarsComponent::UVoxelStarsComponent()
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	SetAffectDynamicIndirectLighting(false);
	SetCanEverAffectNavigation(false);
	SetTranslucentSortPriority(-1);
	bUseAttachParentBound = true;
	bVisibleInRayTracing = false;
}

int32 UVoxelStarsComponent::Build()
{
	UDataTable* Catalog = LoadObject<UDataTable>(nullptr, TEXT("/CelestialVault/Data/DT_HYGCatalog_10K.DT_HYGCatalog_10K"));
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/CelestialVault/Meshes/SM_Plane_FacingX.SM_Plane_FacingX"));
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/CelestialVault/Materials/MI_StarsStar_EnergyConservative.MI_StarsStar_EnergyConservative"));
	// The rows are read as CelestialVault's own row type, so check the table really holds it.
	if (!Catalog || !Plane || !Material || Catalog->GetRowStruct()->GetFName() != TEXT("CelestialStarInputData"))
	{
		UE_LOG(LogVoxelSky, Error, TEXT("Sky: CelestialVault's star catalog, plane or star material is missing; is the CelestialVault plugin enabled? No stars."));
		return 0;
	}
	SetStaticMesh(Plane);
	SetMaterial(0, Material);
	return AddStars(*Catalog);
}

int32 UVoxelStarsComponent::AddStars(const UDataTable& Catalog)
{
	SetNumCustomDataFloats(StarData);
	TArray<FTransform> Places;
	TArray<float> Data;
	for (const TPair<FName, uint8*>& Row : Catalog.GetRowMap())
	{
		const FCelestialStarInputData& Star = *reinterpret_cast<const FCelestialStarInputData*>(Row.Value);
		if (Star.Magnitude > FaintestMagnitude) { continue; }
		// Right-handed sky coordinates into Unreal's left-handed frame.
		Places.Add(FTransform(UCelestialMaths::RADECToXYZ_RH(Star.RA * 15.0, Star.DEC, VaultRadius) * FVector(1.0, -1.0, 1.0)));
		const FLinearColor Color = UCelestialMaths::BVtoLinearColor(static_cast<float>(Star.ColorIndex));
		Data.Append({Color.R, Color.G, Color.B, static_cast<float>(Star.Magnitude)});
	}
	AddInstances(Places, false);
	for (int32 Index = 0; Index < Places.Num(); ++Index)
	{
		SetCustomData(Index, TArrayView<const float>(Data.GetData() + Index * StarData, StarData), false);
	}
	MarkRenderStateDirty();
	return Places.Num();
}
