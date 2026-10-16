#include "Terrain/VoxelChunkActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PointLightComponent.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/VoxelTerrainCore.h"

AVoxelChunkActor::AVoxelChunkActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	Mesh->SetVisibleInRayTracing(false);
	RootComponent = Mesh;
	Mesh->bUseComplexAsSimpleCollision = true;
	// Cook collision right away, so the ground exists the moment the player lands on it.
	Mesh->bUseAsyncCooking = false;
	Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Mesh->SetMobility(EComponentMobility::Movable);
	DetailsMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("DetailsMesh"));
	DetailsMesh->SetVisibleInRayTracing(false);
	DetailsMesh->SetupAttachment(Mesh);
	DetailsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DetailsMesh->SetCastShadow(false);
	DetailsMesh->bAffectDistanceFieldLighting = false;
	DetailsMesh->SetMobility(EComponentMobility::Movable);
	LitMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("LitMesh"));
	LitMesh->SetVisibleInRayTracing(false);
	LitMesh->SetupAttachment(Mesh);
	LitMesh->bUseComplexAsSimpleCollision = true;
	LitMesh->bUseAsyncCooking = false;
	LitMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	LitMesh->SetCastShadow(false);
	LitMesh->SetMobility(EComponentMobility::Movable);
}

namespace
{
	enum ESection : int32
	{
		SolidSection = 0,
		LiquidSection = 1,
		CutoutSection = 2,
		/** On DetailsMesh. */
		DetailsSection = 0,
		/** On LitMesh. */
		LitSection = 0,
	};

	/** Plants fade out of view past this distance, in centimeters. */
	constexpr int32 PlantCullDistance = 15000;

	/** Block lights switch off past this distance, fading over the last LightFadeRange, in centimeters. */
	constexpr float LightCullDistance = 5000.f;
	constexpr float LightFadeRange = 1000.f;

	/** Where a plant instance stands in the chunk actor's space: its block's bottom center, turned a quarter
	 *  turn by a hash of its position so a meadow does not repeat. */
	FTransform PlantTransform(const FVoxelBlockSpot& Plant)
	{
		const FIntVector& Block = Plant.Block;
		const uint32 Hash = HashCombineFast(GetTypeHash(Block), Plant.Number);
		// Unreal's X, Y, Z are the world's x, z and height.
		const FVector Location(Block.X + 0.5, Block.Z + 0.5, Block.Y);
		return FTransform(FRotator(0.0, 90.0 * (Hash & 3), 0.0), Location * FVoxelTerrainCore::BlockSize);
	}
}

void AVoxelChunkActor::ShowMesh(const FVoxelSectionMeshes& Meshes, const FVoxelChunkMaterials& Materials)
{
	// Intermediate section uploads must not cook the previous solid again.
	if (FProcMeshSection* Previous = Mesh->GetProcMeshSection(SolidSection)) { Previous->bEnableCollision = false; }
	ShowSection(*Mesh, SolidSection, Meshes.Solid, Materials.Terrain);
	ShowSection(*Mesh, LiquidSection, Meshes.Liquid, Materials.Liquid);
	ShowSection(*Mesh, CutoutSection, Meshes.Cutout, Materials.Cutout);
	ShowSection(*DetailsMesh, DetailsSection, Meshes.Details, Materials.Details);
	ShowSection(*LitMesh, LitSection, Meshes.Lit, Materials.Terrain, true);
	FinishSolidCollision();
}

void AVoxelChunkActor::FinishSolidCollision()
{
	FProcMeshSection* Solid = Mesh->GetProcMeshSection(SolidSection);
	if (!Solid) { return; }
	if (Solid->ProcIndexBuffer.Num() < 3) { return; }
	Solid->bEnableCollision = true;
	// The existing index cannot resize: self-assignment retains buffers and refreshes collision, bounds and rendering.
	Mesh->SetProcMeshSection(SolidSection, *Solid);
}

void AVoxelChunkActor::ShowPlants(const TArray<FVoxelBlockSpot>& Plants, const TMap<uint16, TObjectPtr<UStaticMesh>>& PlantMeshes)
{
	TMap<uint16, TArray<FTransform>> ByKind;
	for (const FVoxelBlockSpot& Plant : Plants)
	{
		ByKind.FindOrAdd(Plant.Number).Add(PlantTransform(Plant));
	}
	for (const TPair<uint16, TObjectPtr<UInstancedStaticMeshComponent>>& Existing : PlantComponents)
	{
		if (!ByKind.Contains(Existing.Key))
		{
			Existing.Value->ClearInstances();
		}
	}
	for (const TPair<uint16, TArray<FTransform>>& Kind : ByKind)
	{
		const TObjectPtr<UStaticMesh>* PlantMesh = PlantMeshes.Find(Kind.Key);
		if (!PlantMesh)
		{
			continue;
		}
		UInstancedStaticMeshComponent* Component = PlantComponent(Kind.Key, *PlantMesh);
		Component->ClearInstances();
		Component->AddInstances(Kind.Value, false);
		Component->UpdateBounds();
	}
}

void AVoxelChunkActor::SetDetailDistance(float Distance)
{
	DetailsMesh->SetVisibility(Distance > 0.f);
	// Unreal culls by the distance to the bounds' edge, so a chunk is drawn while any of it is near enough.
	DetailsMesh->SetCullDistance(Distance);
}

void AVoxelChunkActor::SetRayTracingView(const FVector& Center, double Distance)
{
	const double DistanceSquared = FMath::Square(Distance);
	TInlineComponentArray<UMeshComponent*> Components(this);
	for (UMeshComponent* Component : Components)
	{
		Component->SetVisibleInRayTracing(Component->GetBounds().GetBox().ComputeSquaredDistanceToPoint(Center) <= DistanceSquared);
	}
}

void AVoxelChunkActor::ShowLights(const TArray<FVoxelBlockSpot>& Lights, const TMap<uint16, FVoxelBlockLight>& BlockLights, float CandelaPerLevel)
{
	TMap<FIntVector, const FVoxelBlockLight*> Wanted;
	for (const FVoxelBlockSpot& Spot : Lights)
	{
		if (const FVoxelBlockLight* Light = BlockLights.Find(Spot.Number))
		{
			Wanted.Add(Spot.Block, Light);
		}
	}
	RemoveLightsBut(Wanted);
	for (const TPair<FIntVector, const FVoxelBlockLight*>& Light : Wanted)
	{
		FVoxelChunkLight& Shown = LightComponents.FindOrAdd(Light.Key);
		if (!Shown.Component)
		{
			Shown.Component = NewLightComponent(Light.Key);
		}
		Shown.Intensity = Light.Value->Level * CandelaPerLevel;
		Shown.Flicker = Light.Value->Flicker;
		Shown.Component->SetLightFColor(Light.Value->Color);
		Shown.Component->SetIntensity(Shown.Intensity);
		// Light level is how many blocks the light reaches, as in Minecraft.
		Shown.Component->SetAttenuationRadius(Light.Value->Level * FVoxelTerrainCore::BlockSize);
	}
}

void AVoxelChunkActor::RemoveLightsBut(const TMap<FIntVector, const FVoxelBlockLight*>& Wanted)
{
	for (auto Existing = LightComponents.CreateIterator(); Existing; ++Existing)
	{
		if (!Wanted.Contains(Existing.Key()))
		{
			Existing.Value().Component->DestroyComponent();
			Existing.RemoveCurrent();
		}
	}
}

void AVoxelChunkActor::ForEachFlickeringLight(TFunctionRef<void(UPointLightComponent&, float, float)> Visit) const
{
	for (const TPair<FIntVector, FVoxelChunkLight>& Light : LightComponents)
	{
		if (Light.Value.Flicker > 0.f) { Visit(*Light.Value.Component, Light.Value.Intensity, Light.Value.Flicker); }
	}
}

UPointLightComponent* AVoxelChunkActor::NewLightComponent(const FIntVector& Block)
{
	UPointLightComponent* Component = NewObject<UPointLightComponent>(this);
	Component->SetupAttachment(RootComponent);
	// A little above the block's middle, where a torch's flame is. Unreal's X, Y, Z are the world's x, z and height.
	Component->SetRelativeLocation(FVector(Block.X + 0.5, Block.Z + 0.5, Block.Y + 0.6) * FVoxelTerrainCore::BlockSize);
	Component->SetIntensityUnits(ELightUnits::Candelas);
	Component->SetSourceRadius(5.f);
	Component->MaxDrawDistance = LightCullDistance;
	Component->MaxDistanceFadeRange = LightFadeRange;
	Component->RegisterComponent();
	return Component;
}

UInstancedStaticMeshComponent* AVoxelChunkActor::PlantComponent(uint16 Number, UStaticMesh* PlantMesh)
{
	if (const TObjectPtr<UInstancedStaticMeshComponent>* Existing = PlantComponents.Find(Number))
	{
		return Existing->Get();
	}
	UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this);
	Component->SetVisibleInRayTracing(false);
	Component->SetupAttachment(RootComponent);
	Component->SetStaticMesh(PlantMesh);
	// Plants never block anything; walking reads passable blocks from the movement code.
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCullDistances(0, PlantCullDistance);
	Component->RegisterComponent();
	PlantComponents.Add(Number, Component);
	return Component;
}

void AVoxelChunkActor::ShowSection(UProceduralMeshComponent& Target, int32 Section, const FVoxelSectionMesh& SectionMesh,
	UMaterialInterface* Material, bool bCollision)
{
	if (SectionMesh.Triangles.IsEmpty())
	{
		Target.ClearMeshSection(Section);
		return;
	}
	Target.CreateMeshSection(Section, SectionMesh.Vertices, SectionMesh.Triangles, SectionMesh.Normals, SectionMesh.UV0,
		SectionMesh.UV1, SectionMesh.UV2, SectionMesh.UV3, SectionMesh.Colors, SectionMesh.Tangents, bCollision);
	Target.SetMaterial(Section, Material);
}
