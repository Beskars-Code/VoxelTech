#include "Horizon/VoxelHorizonActor.h"

#include "Horizon/VoxelHorizonCore.h"
#include "Horizon/Rendering/VoxelHorizonMeshComponent.h"

AVoxelHorizonActor::AVoxelHorizonActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UVoxelHorizonMeshComponent>(TEXT("Horizon"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->bVisibleInRayTracing = false;
	Mesh->bAffectDynamicIndirectLighting = false;
	Mesh->bAffectDistanceFieldLighting = false;
	Mesh->SetCanEverAffectNavigation(false);
	SetActorHiddenInGame(true);
}

void AVoxelHorizonActor::Show(FVoxelHorizonMeshes&& Meshes, UMaterialInterface* Solid, UMaterialInterface* Cutout,
	UMaterialInterface* Water)
{
	Mesh->SetMaterial(0, Solid);
	Mesh->SetMaterial(1, Cutout);
	Mesh->SetMaterial(2, Water);
	Mesh->SetMeshes(MoveTemp(Meshes));
}

void AVoxelHorizonActor::SetVisible(bool bVisible)
{
	SetActorHiddenInGame(!bVisible);
}
