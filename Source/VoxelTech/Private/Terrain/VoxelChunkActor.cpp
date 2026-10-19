#include "Terrain/VoxelChunkActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PointLightComponent.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/VoxelChunkMeshes.h"
#include "Terrain/VoxelTerrainCore.h"

namespace
{
	void ConfigureSurfaceMesh(UProceduralMeshComponent& Target)
	{
		Target.SetVisibleInRayTracing(false);
		Target.bUseComplexAsSimpleCollision = true;
		Target.bUseAsyncCooking = true;
		Target.SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Target.SetMobility(EComponentMobility::Movable);
	}
}

AVoxelChunkActor::AVoxelChunkActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	// Cook collision on worker threads: walking reads blocks, so only the third-person camera hits it.
	ConfigureSurfaceMesh(*Mesh);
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
	LitMesh->bUseAsyncCooking = true;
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

	/** Where a plant instance stands in the chunk actor's space: its block's bottom center, turned to its facing when it
	 *  faces a side (a wall torch), otherwise a quarter turn by a hash of its position so a meadow does not repeat. */
	FTransform PlantTransform(const FVoxelBlockSpot& Plant)
	{
		const FIntVector& Block = Plant.Block;
		const double Yaw = 90.0 * FVoxelFacing::PlantTurns(Plant.Number, Block, Plant.Facing, Plant.bSingleCell);
		// Unreal's X, Y, Z are the world's x, z and height.
		const FVector Location(Block.X + 0.5, Block.Z + 0.5, Block.Y);
		return FTransform(FRotator(0.0, Yaw, 0.0), Location * FVoxelTerrainCore::BlockSize);
	}

	/** Gives a shown section collision or takes it away, and cooks the component's collision again. */
	void SetSectionCollision(UProceduralMeshComponent& Target, int32 Section, bool bCollision)
	{
		FProcMeshSection* Shown = Target.GetProcMeshSection(Section);
		if (!Shown || Shown->ProcIndexBuffer.Num() < 3 || Shown->bEnableCollision == bCollision) { return; }
		Shown->bEnableCollision = bCollision;
		// Chunk meshes have no convex shapes: this only cooks again, without uploading the mesh again.
		Target.ClearCollisionConvexMeshes();
	}
}

void AVoxelChunkActor::ShowMesh(const FVoxelChunkMeshes& Meshes, const FVoxelChunkMaterials& Materials, bool bCollision)
{
	for (int32 Level = 0; Level < Meshes.Bands.Num(); ++Level)
	{
		const FVoxelChunkMeshBand& Band = Meshes.Bands[Level];
		if (Band.IsEmpty()) { continue; }
		ShowSurfaceBand(FindOrCreateSurfaceBand(Level), Band, Materials);
	}
	RemoveUnusedSurfaceBands(Meshes.Bands);
	ShowSection(*DetailsMesh, DetailsSection, Meshes.Details, Materials.Details);
	ShowSection(*LitMesh, LitSection, Meshes.Lit, Materials.Terrain);
	SetCollision(bCollision);
}

UProceduralMeshComponent& AVoxelChunkActor::FindOrCreateSurfaceBand(int32 Level)
{
	if (Level == 0) { return *Mesh; }
	if (const TObjectPtr<UProceduralMeshComponent>* Existing = SurfaceBands.Find(Level)) { return **Existing; }
	UProceduralMeshComponent* Created = NewObject<UProceduralMeshComponent>(this,
		MakeUniqueObjectName(this, UProceduralMeshComponent::StaticClass(), *FString::Printf(TEXT("SurfaceBand_%d"), Level)));
	Created->SetupAttachment(Mesh);
	ConfigureSurfaceMesh(*Created);
	Created->RegisterComponent();
	SurfaceBands.Add(Level, Created);
	return *Created;
}

void AVoxelChunkActor::ShowSurfaceBand(UProceduralMeshComponent& Target, const FVoxelChunkMeshBand& Band,
	const FVoxelChunkMaterials& Materials)
{
	// Intermediate section uploads must not cook the previous solid again.
	if (FProcMeshSection* Previous = Target.GetProcMeshSection(SolidSection)) { Previous->bEnableCollision = false; }
	ShowSection(Target, SolidSection, Band.Solid, Materials.Terrain);
	ShowSection(Target, LiquidSection, Band.Liquid, Materials.Liquid);
	ShowSection(Target, CutoutSection, Band.Cutout, Materials.Cutout);
}

void AVoxelChunkActor::RemoveUnusedSurfaceBands(TConstArrayView<FVoxelChunkMeshBand> Bands)
{
	if (Bands.IsEmpty() || Bands[0].IsEmpty()) { Mesh->ClearAllMeshSections(); }
	for (auto It = SurfaceBands.CreateIterator(); It; ++It)
	{
		if (It.Key() < Bands.Num() && !Bands[It.Key()].IsEmpty()) { continue; }
		It.Value()->DestroyComponent();
		It.RemoveCurrent();
	}
}

void AVoxelChunkActor::SetCollision(bool bCollision)
{
	SetSectionCollision(*Mesh, SolidSection, bCollision);
	for (const TPair<int32, TObjectPtr<UProceduralMeshComponent>>& Band : SurfaceBands)
	{
		SetSectionCollision(*Band.Value, SolidSection, bCollision);
	}
	SetSectionCollision(*LitMesh, LitSection, bCollision);
}

void AVoxelChunkActor::ShowPlants(const TArray<FVoxelBlockSpot>& Plants, const TMap<uint16, TObjectPtr<UStaticMesh>>& PlantMeshes,
	const TMap<uint16, TObjectPtr<UStaticMesh>>& WallMeshes)
{
	TMap<uint16, TArray<FTransform>> Standing;
	TMap<uint16, TArray<FTransform>> OnWalls;
	for (const FVoxelBlockSpot& Plant : Plants)
	{
		const bool bOnWall = FVoxelFacing::IsSide(Plant.Facing) && WallMeshes.Contains(Plant.Number);
		(bOnWall ? OnWalls : Standing).FindOrAdd(Plant.Number).Add(PlantTransform(Plant));
	}
	ShowInstances(Standing, PlantMeshes, PlantComponents);
	ShowInstances(OnWalls, WallMeshes, WallComponents);
}

void AVoxelChunkActor::ShowInstances(const TMap<uint16, TArray<FTransform>>& ByKind, const TMap<uint16, TObjectPtr<UStaticMesh>>& Meshes,
	TMap<uint16, TObjectPtr<UInstancedStaticMeshComponent>>& Components)
{
	for (const TPair<uint16, TObjectPtr<UInstancedStaticMeshComponent>>& Existing : Components)
	{
		if (!ByKind.Contains(Existing.Key))
		{
			Existing.Value->ClearInstances();
		}
	}
	for (const TPair<uint16, TArray<FTransform>>& Kind : ByKind)
	{
		const TObjectPtr<UStaticMesh>* KindMesh = Meshes.Find(Kind.Key);
		if (!KindMesh)
		{
			continue;
		}
		UInstancedStaticMeshComponent* Component = PlantComponent(Kind.Key, *KindMesh, Components);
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

void AVoxelChunkActor::SetRayTracingView(const FVector& Center, double Distance, bool bDetails)
{
	const double DistanceSquared = FMath::Square(Distance);
	TInlineComponentArray<UMeshComponent*> Components(this);
	for (UMeshComponent* Component : Components)
	{
		const bool bNear = Component->GetBounds().GetBox().ComputeSquaredDistanceToPoint(Center) <= DistanceSquared;
		Component->SetVisibleInRayTracing(bNear && (bDetails || Component != DetailsMesh));
	}
}

void AVoxelChunkActor::ShowLights(const TArray<FVoxelBlockSpot>& Lights, const TMap<uint16, FVoxelBlockLight>& BlockLights, float CandelaPerLevel)
{
	TMap<FIntVector, const FVoxelBlockSpot*> Wanted;
	for (const FVoxelBlockSpot& Spot : Lights)
	{
		if (BlockLights.Contains(Spot.Number))
		{
			Wanted.Add(Spot.Block, &Spot);
		}
	}
	RemoveLightsBut(Wanted);
	// A plant giving light casts no shadow: its parts right under the flame (a tall torch's collar) would throw a
	// shape blocks wide onto the ground around it.
	for (const TMap<uint16, TObjectPtr<UInstancedStaticMeshComponent>>* Components : {&PlantComponents, &WallComponents})
	{
		for (const TPair<uint16, TObjectPtr<UInstancedStaticMeshComponent>>& Kind : *Components)
		{
			if (BlockLights.Contains(Kind.Key) && Kind.Value->CastShadow)
			{
				Kind.Value->SetCastShadow(false);
			}
		}
	}
	for (const TPair<FIntVector, const FVoxelBlockSpot*>& Wish : Wanted)
	{
		const FVoxelBlockSpot& Spot = *Wish.Value;
		const FVoxelBlockLight& Light = BlockLights[Spot.Number];
		FVoxelChunkLight& Shown = LightComponents.FindOrAdd(Spot.Block);
		if (!Shown.Component)
		{
			Shown.Component = NewLightComponent();
		}
		// Unreal's X, Y, Z are the world's x, z and height.
		const FVector Block(Spot.Block.X, Spot.Block.Z, Spot.Block.Y);
		Shown.Component->SetRelativeLocation((Block + Light.Spots[static_cast<int32>(Spot.Facing)]) * FVoxelTerrainCore::BlockSize);
		Shown.Intensity = Light.Level * CandelaPerLevel;
		Shown.Flicker = Light.Flicker;
		Shown.Component->SetLightFColor(Light.Color);
		Shown.Component->SetIntensity(Shown.Intensity);
		// Light level is how many blocks the light reaches, as in Minecraft.
		Shown.Component->SetAttenuationRadius(Light.Level * FVoxelTerrainCore::BlockSize);
	}
}

void AVoxelChunkActor::RemoveLightsBut(const TMap<FIntVector, const FVoxelBlockSpot*>& Wanted)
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

UPointLightComponent* AVoxelChunkActor::NewLightComponent()
{
	UPointLightComponent* Component = NewObject<UPointLightComponent>(this);
	Component->SetupAttachment(RootComponent);
	Component->SetIntensityUnits(ELightUnits::Candelas);
	Component->SetSourceRadius(5.f);
	Component->MaxDrawDistance = LightCullDistance;
	Component->MaxDistanceFadeRange = LightFadeRange;
	Component->RegisterComponent();
	return Component;
}

UInstancedStaticMeshComponent* AVoxelChunkActor::PlantComponent(uint16 Number, UStaticMesh* PlantMesh,
	TMap<uint16, TObjectPtr<UInstancedStaticMeshComponent>>& Components)
{
	if (const TObjectPtr<UInstancedStaticMeshComponent>* Existing = Components.Find(Number))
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
	Components.Add(Number, Component);
	return Component;
}

void AVoxelChunkActor::ShowSection(UProceduralMeshComponent& Target, int32 Section, const FVoxelSectionMesh& SectionMesh,
	UMaterialInterface* Material)
{
	if (SectionMesh.Triangles.IsEmpty())
	{
		Target.ClearMeshSection(Section);
		return;
	}
	Target.CreateMeshSection(Section, SectionMesh.Vertices, SectionMesh.Triangles, SectionMesh.Normals, SectionMesh.UV0,
		SectionMesh.UV1, SectionMesh.UV2, SectionMesh.UV3, SectionMesh.Colors, SectionMesh.Tangents, false);
	Target.SetMaterial(Section, Material);
}
