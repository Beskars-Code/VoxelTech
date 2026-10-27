#include "Lighting/VoxelLightingSubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/VoxelCreatureMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Horizon/VoxelHorizonSubsystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UObject/UObjectIterator.h"
#include "VoxelLightWorld.h"

namespace
{
	constexpr int32 Side = FVoxelTerrainCore::SectionBlocks;
	/** Bodies within this many centimeters of the camera cast shadows (the voxel lighting's caster grid reaches 48 blocks). */
	constexpr double CasterReach = 4800.0;
	/** The voxel lighting reads the terrain's loaded sections and column surfaces, and far terrain's drawn tiles. */
	class FTerrainLightSource final : public IVoxelLightSource
	{
	public:
		FTerrainLightSource(const UVoxelTerrainSubsystem& InTerrain, const UVoxelHorizonSubsystem* InHorizon) : Terrain(InTerrain), Horizon(InHorizon) {}

		virtual bool ReadSection(const FIntVector& Key, TArray<uint16>& OutBlocks) const override
		{
			const TArray<uint16>* Blocks = Terrain.FindSection(Key);
			if (!Blocks) { return false; }
			OutBlocks = *Blocks;
			return true;
		}

		virtual bool ReadTops(const FIntPoint& Chunk, TArray<FVoxelLightTops>& OutTops) const override
		{
			// The terrain keeps every loaded column's surfaces, worked out when its blocks were stored.
			const TArray<FVoxelColumnSurface>* Surfaces = Terrain.FindColumnSurfaces(Chunk);
			if (!Surfaces || Surfaces->Num() != Side * Side) { return false; }
			OutTops.Reset(Side * Side);
			for (const FVoxelColumnSurface& Surface : *Surfaces) { OutTops.Add(TopsOf(Surface)); }
			return true;
		}

		virtual void ReadFarTops(const FIntRect& Blocks, TFunctionRef<void(const FVoxelLightFarPatch&)> Visit) const override
		{
			if (!Horizon) { return; }
			Horizon->ReadDrawnTops(Blocks, [&Visit](const FVoxelHorizonTileKey& Key, TConstArrayView<uint16> Tops)
			{
				Visit(FVoxelLightFarPatch{Key.Blocks().Min, 1 << Key.Level, FVoxelHorizonTileKey::Cells, Tops});
			});
		}

	private:
		/** Where the sky stops shining straight down (the top solid block, leaves too, or liquid) and the ground under it. */
		static FVoxelLightTops TopsOf(const FVoxelColumnSurface& Surface)
		{
			const int32 Sky = FMath::Clamp(FMath::Max(Surface.SolidHeight, Surface.LiquidHeight), 0, int32(MAX_uint16));
			return {static_cast<uint16>(Sky), static_cast<uint16>(FMath::Clamp(Surface.GroundHeight, 0, Sky))};
		}

		const UVoxelTerrainSubsystem& Terrain;
		const UVoxelHorizonSubsystem* Horizon;
	};

	bool IsNearbyBody(const UVoxelCreatureMeshComponent& Body, const UWorld* World, const FVector& Camera)
	{
		return Body.GetWorld() == World && Body.IsRegistered() && FVector::DistSquared(Body.Bounds.Origin, Camera) <= FMath::Square(CasterReach);
	}

	/** Every body near the camera, nearest first, hidden ones too: the player's own in first person, and creatures out
	 *  of view whose shadows reach into it. */
	TArray<const UVoxelCreatureMeshComponent*> NearbyBodies(const UWorld* World, const FVector& Camera)
	{
		TArray<TPair<double, const UVoxelCreatureMeshComponent*>> Found;
		for (TObjectIterator<UVoxelCreatureMeshComponent> It; It; ++It)
		{
			if (IsNearbyBody(**It, World, Camera)) { Found.Emplace(FVector::DistSquared(It->Bounds.Origin, Camera), *It); }
		}
		Found.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
		TArray<const UVoxelCreatureMeshComponent*> Bodies;
		for (const auto& Entry : Found) { Bodies.Add(Entry.Value); }
		return Bodies;
	}

	/** Adds a body's parts as casters, up to the lighting's limit. */
	void AddCasters(const TArray<FVoxelPartBox>& Parts, TArray<FVoxelLightCaster>& Casters)
	{
		for (const FVoxelPartBox& Part : Parts)
		{
			if (Casters.Num() >= FVoxelLightWorld::MaxCasters) { return; }
			Casters.Add({Part.ToWorld.ToMatrixWithScale(), FBox3f(Part.Bounds)});
		}
	}
}

void UVoxelLightingSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	Light = MakeShared<FVoxelLightWorld>(InWorld);
	UVoxelTerrainSubsystem* Found = InWorld.GetSubsystem<UVoxelTerrainSubsystem>();
	if (!Found) { return; }
	Terrain = Found;
	Found->OnCoreReady.AddUObject(this, &UVoxelLightingSubsystem::HandleCoreReady);
	Found->OnColumnsChanged.AddUObject(this, &UVoxelLightingSubsystem::HandleColumnsChanged);
	if (Found->GetCore()) { HandleCoreReady(); }
}

void UVoxelLightingSubsystem::Deinitialize()
{
	if (UVoxelTerrainSubsystem* Found = Terrain.Get())
	{
		Found->OnCoreReady.RemoveAll(this);
		Found->OnColumnsChanged.RemoveAll(this);
	}
	Light.Reset();
	Super::Deinitialize();
}

bool UVoxelLightingSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVoxelLightingSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelLightingSubsystem, STATGROUP_Tickables);
}

void UVoxelLightingSubsystem::SetLightParams(const FVoxelLightParams& Params)
{
	if (Light) { Light->SetParams(Params); }
}

void UVoxelLightingSubsystem::HandleCoreReady()
{
	const UVoxelTerrainSubsystem* Found = Terrain.Get();
	if (!Light || !Found || !Found->GetCore()) { return; }
	Light->SetBlocks(Found->GetCore()->LightBlocks());
}

void UVoxelLightingSubsystem::HandleColumnsChanged(const FIntRect& Columns)
{
	if (!Light) { return; }
	// An empty rectangle is a new map: everything is read again.
	if (Columns.IsEmpty())
	{
		Light->Reset();
		return;
	}
	for (int32 Z = Columns.Min.Y; Z < Columns.Max.Y; ++Z)
	{
		for (int32 X = Columns.Min.X; X < Columns.Max.X; ++X) { Light->MarkColumnChanged(FIntPoint(X, Z)); }
	}
}

TOptional<FVector> UVoxelLightingSubsystem::CameraLocation() const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager) { return {}; }
	return Player->PlayerCameraManager->GetCameraLocation();
}

void UVoxelLightingSubsystem::GatherCasters(const FVector& Camera)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLight_GatherCasters);
	TArray<FVoxelLightCaster> Casters;
	TArray<FVoxelPartBox> Parts;
	for (const UVoxelCreatureMeshComponent* Body : NearbyBodies(GetWorld(), Camera))
	{
		Parts.Reset();
		Body->GetPartBoxes(Parts);
		AddCasters(Parts, Casters);
	}
	Light->SetCasters(MoveTemp(Casters));
}

void UVoxelLightingSubsystem::Tick(float DeltaTime)
{
	const UVoxelTerrainSubsystem* Found = Terrain.Get();
	const TOptional<FVector> Camera = CameraLocation();
	if (!Light || !Found || !Found->GetCore() || !Camera) { return; }
	GatherCasters(*Camera);
	UVoxelHorizonSubsystem* Horizon = GetWorld()->GetSubsystem<UVoxelHorizonSubsystem>();
	if (Horizon)
	{
		for (const FIntRect& Changed : Horizon->TakeDrawnChanges()) { Light->MarkFarChanged(Changed); }
		const FVector2D Planet = Horizon->GetPlanet();
		Light->SetPlanet(static_cast<float>(Planet.X), static_cast<float>(Planet.Y));
	}
	Light->Update(*Camera, FTerrainLightSource(*Found, Horizon));
}
