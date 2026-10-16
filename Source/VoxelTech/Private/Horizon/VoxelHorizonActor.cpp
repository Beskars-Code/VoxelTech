#include "Horizon/VoxelHorizonActor.h"

#include "Horizon/VoxelHorizonCore.h"
#include "Horizon/Rendering/VoxelHorizonMeshComponent.h"
#include "Engine/World.h"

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

void AVoxelHorizonActor::Show(FVoxelHorizonMeshes&& Meshes, UMaterialInterface* Solid, UMaterialInterface* Water, float Span)
{
	bCanMorph = Meshes.Surface.bCanMorph;
	Mesh->SetCustomPrimitiveDataVector4(0, FVector4(GetActorLocation().X, GetActorLocation().Y, Span, -100.f));
	Meshes.Surface = {};
	Mesh->SetMaterial(0, Solid);
	Mesh->SetMaterial(1, Water);
	Mesh->SetMeshes(MoveTemp(Meshes));
}

void AVoxelHorizonActor::SetVisible(bool bVisible, bool bMorph)
{
	if (bVisible && IsHidden())
	{
		const float Start = bCanMorph && bMorph ? GetWorld()->GetTimeSeconds() : -100.f;
		Mesh->SetCustomPrimitiveDataFloat(3, Start);
	}
	SetActorHiddenInGame(!bVisible);
}
