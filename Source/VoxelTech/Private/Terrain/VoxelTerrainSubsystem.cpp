#include "Terrain/VoxelTerrainSubsystem.h"

#include "Async/Async.h"
#include "Terrain/Generation/VoxelColumnGeneration.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "ModuleBindings/Tables/DefinitionFileTable.g.h"
#include "ModuleBindings/Tables/SectionTable.g.h"
#include "ModuleBindings/Tables/WorldSpawnTable.g.h"
#include "ModuleBindings/Tables/WorldTable.g.h"
#include "Player/VoxelCharacter.h"
#include "Player/VoxelLocationSubsystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Tasks/Task.h"
#include "TimerManager.h"
#include "Terrain/VoxelChunkActor.h"
#include "Terrain/VoxelChunkMeshes.h"
#include "Terrain/VoxelPlantMesh.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelWaterViewActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

#define LOCTEXT_NAMESPACE "VoxelTerrain"

namespace
{
	constexpr int32 Side = FVoxelTerrainCore::SectionBlocks;
	constexpr int32 Padded = FVoxelTerrainCore::PaddedSide;
	constexpr int32 MaxMeshJobs = 16;
	constexpr double RayTracingDistance = 12800.0;

	/** Created by Tools/assets/setup_editor_assets.py. */
	const TCHAR* TerrainMaterialPath = TEXT("/Game/Terrain/M_VoxelTerrain.M_VoxelTerrain");
	const TCHAR* LiquidMaterialPath = TEXT("/Game/Terrain/M_VoxelWater.M_VoxelWater");
	const TCHAR* PlantMaterialPath = TEXT("/Game/Terrain/M_VoxelPlant.M_VoxelPlant");
	/** Models of blocks giving light (a torch): no wind, and their glowing voxels shine. */
	const TCHAR* GlowModelMaterialPath = TEXT("/Game/Terrain/M_VoxelGlowModel.M_VoxelGlowModel");
	const TCHAR* CutoutMaterialPath = TEXT("/Game/Terrain/M_VoxelLeaves.M_VoxelLeaves");
	const TCHAR* DetailsMaterialPath = TEXT("/Game/Terrain/M_VoxelDetails.M_VoxelDetails");

	TAutoConsoleVariable<float> CVarDetailDistance(
		TEXT("voxel.Terrain.DetailDistance"), 50.f,
		TEXT("Meters from the camera within which raised details (and the real voxels of leaves) are drawn; "
			 "they fade out toward it. Read when the terrain starts."));

	TAutoConsoleVariable<bool> CVarDetailsRayTracing(
		TEXT("voxel.Terrain.DetailsRayTracing"), false,
		TEXT("Puts the raised details' volumes in ray tracing too, as they used to be, to compare: Lumen ignores their "
			 "mask and takes each shell for a solid lid over its face, darkening narrow places. Applies within half a second."));

	TAutoConsoleVariable<int32> CVarDetailsDebug(
		TEXT("voxel.Terrain.DetailsDebug"), 0,
		TEXT("Raised details debug view: 0 off; 1 tints what each part of a face's details volume draws (its shell green, "
			 "a skirt along an open edge red, a walk that ran out of steps magenta); 2 draws nothing through skirts, as "
			 "before they existed. Applies within half a second."));

	TAutoConsoleVariable<float> CVarLightBrightness(
		TEXT("voxel.Terrain.LightBrightness"), 4.f,
		TEXT("Candela per light level of a block's point light (a torch is level 14). Read when the terrain starts."));

	TAutoConsoleVariable<int32> CVarMeshBandSections(
		TEXT("voxel.Terrain.MeshBandSections"), 4,
		TEXT("Vertical sections per main terrain mesh. Smaller bands tighten shadow bounds; "
			 "256 restores whole-column grouping for comparisons. Read when a column uploads."));

	/** Gives a terrain material the voxel atlas and how far from the camera to step through it. */
	void SetDetailParameters(UMaterialInstanceDynamic* Target, const FVoxelDetailAtlas& Detail)
	{
		Target->SetTextureParameterValue(TEXT("VoxelAtlas"), Detail.Texture);
		Target->SetScalarParameterValue(TEXT("SlicesPerRow"), Detail.SlicesPerRow);
		Target->SetScalarParameterValue(TEXT("MarchDistance"), CVarDetailDistance.GetValueOnGameThread() * 100.f);
	}

	/** The material at Path, or the engine's default (logged) when the asset is missing. */
	UMaterialInterface* LoadMaterialOrDefault(const TCHAR* Path)
	{
		if (UMaterialInterface* Found = LoadObject<UMaterialInterface>(nullptr, Path))
		{
			return Found;
		}
		UE_LOG(LogVoxelTerrain, Error, TEXT("Missing %s. Run Tools/assets/setup_editor_assets.py (see HOWTOSTART.md)."), Path);
		return UMaterial::GetDefaultMaterial(MD_Surface);
	}

	/** Floor division and its matching remainder, for negative block coordinates. */
	int32 FloorDiv(int32 Value, int32 Divisor)
	{
		return Value >= 0 ? Value / Divisor : (Value - Divisor + 1) / Divisor;
	}

	int32 FloorMod(int32 Value, int32 Divisor)
	{
		return Value - FloorDiv(Value, Divisor) * Divisor;
	}

	/** The six face neighbors, as (ChunkX, Level, ChunkZ) steps. */
	const FIntVector NeighborSteps[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

	int32 BlockIndex(int32 X, int32 Y, int32 Z, int32 Size)
	{
		return X + Size * (Z + Size * Y);
	}

	/**
	 * Where one axis of a cell lands when copying a neighbor's touching layer into the padded border.
	 * Step is the neighbor's direction on this axis (-1, 0 or 1); Free is the cell's position when the axis runs along the face.
	 */
	void PlaceOnAxis(int32 Step, int32 Free, int32& OutSource, int32& OutPadded)
	{
		if (Step == 0)
		{
			OutSource = Free;
			OutPadded = Free + 1;
			return;
		}
		OutSource = Step > 0 ? 0 : Side - 1;
		OutPadded = Step > 0 ? Padded - 1 : 0;
	}

	/** Copies the layer of Source that touches the section into the padded border on the Step side. */
	void CopyTouchingLayer(const TArray<uint16>& Source, const FIntVector& Step, TArray<uint16>& Blocks)
	{
		for (int32 A = 0; A < Side; ++A)
		{
			for (int32 B = 0; B < Side; ++B)
			{
				FIntVector From, To;
				const int32 FreeCoordinates[2] = {A, B};
				int32 NextFree = 0;
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					const int32 Free = Step[Axis] == 0 ? FreeCoordinates[NextFree++] : 0;
					PlaceOnAxis(Step[Axis], Free, From[Axis], To[Axis]);
				}
				Blocks[BlockIndex(To.X, To.Y, To.Z, Padded)] = Source[BlockIndex(From.X, From.Y, From.Z, Side)];
			}
		}
	}

	/** Up to Limit blocks a section update turned to air, in world blocks. */
	TArray<FVoxelRemovedBlock> FindRemovedBlocks(const FSectionType& OldRow, const FSectionType& NewRow, int32 Limit)
	{
		TArray<FVoxelRemovedBlock> Removed;
		if (OldRow.Blocks.Num() != NewRow.Blocks.Num()) { return Removed; }
		const FIntVector Corner = FIntVector(NewRow.ChunkX, NewRow.Level, NewRow.ChunkZ) * Side;
		for (int32 Index = 0; Index < NewRow.Blocks.Num() && Removed.Num() < Limit; ++Index)
		{
			if (OldRow.Blocks[Index] == 0 || NewRow.Blocks[Index] != 0) { continue; }
			// x fastest, then z, then y.
			Removed.Add({Corner + FIntVector(Index % Side, Index / (Side * Side), (Index / Side) % Side), OldRow.Blocks[Index]});
		}
		return Removed;
	}
}

bool UVoxelTerrainSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelTerrainSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		StartTerrain();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelTerrainSubsystem::StartTerrain);
}

void UVoxelTerrainSubsystem::Deinitialize()
{
	++TerrainEpoch;
	if (Generation) { Generation->Cancel(); Generation.Reset(); }
	GetWorld()->GetTimerManager().ClearTimer(GenerationTimer);
	CancelQueuedWork();
	// When the game quits, the game instance and its subsystems may already be gone.
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	UVoxelConnectionSubsystem* ConnectionSubsystem = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
	if (ConnectionSubsystem)
	{
		ConnectionSubsystem->OnTablesReady.Remove(TablesReadyHandle);
		if (UDbConnection* Connection = ConnectionSubsystem->GetConnection())
		{
			Connection->Db->Section->OnInsert.RemoveAll(this);
			Connection->Db->Section->OnUpdate.RemoveAll(this);
			Connection->Db->Section->OnDelete.RemoveAll(this);
			Connection->Db->WorldSpawn->OnInsert.RemoveAll(this);
			Connection->Db->WorldSpawn->OnUpdate.RemoveAll(this);
		}
	}
	Core.Reset();
	Super::Deinitialize();
}

void UVoxelTerrainSubsystem::StartTerrain()
{
	bStarted = true;
	UDbConnection* Connection = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	StartProblem = BuildCore(Connection);
	if (!StartProblem.IsEmpty())
	{
		return;
	}
	Connection->Db->Section->OnInsert.AddDynamic(this, &UVoxelTerrainSubsystem::HandleSectionInsert);
	Connection->Db->Section->OnUpdate.AddDynamic(this, &UVoxelTerrainSubsystem::HandleSectionUpdate);
	Connection->Db->Section->OnDelete.AddDynamic(this, &UVoxelTerrainSubsystem::HandleSectionDelete);
	Connection->Db->WorldSpawn->OnInsert.AddDynamic(this, &UVoxelTerrainSubsystem::HandleSpawnInsert);
	Connection->Db->WorldSpawn->OnUpdate.AddDynamic(this, &UVoxelTerrainSubsystem::HandleSpawnUpdate);
	OnCoreReady.Broadcast();

	// Server edits override the exact local columns built by StartGeneration.
	for (const FSectionType& Row : Connection->Db->Section->Iter())
	{
		StoreSection(Row);
	}
	for (const FWorldSpawnType& Row : Connection->Db->WorldSpawn->Iter())
	{
		UseSpawn(Row);
	}
	GetWorld()->SpawnActor<AVoxelWaterViewActor>();
	UE_LOG(LogVoxelTerrain, Log, TEXT("Meshing %d sections of world %u"), Sections.Num(), WorldId);
	InitializeFirstLoad();
	MeshQueueOrigin = WorkOrigin();
	TryCompleteFirstLoad();
	StartGeneration();
	for (const TPair<FSectionKey, TArray<uint16>>& Section : Sections)
	{
		RequestMesh(Section.Key);
	}
}

void UVoxelTerrainSubsystem::CancelQueuedWork()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(MeshDispatchTimer);
		World->GetTimerManager().ClearTimer(RebuildTimer);
	}
	PendingMeshes.Reset();
	InFlightMeshes.Reset();
	QueuedMeshes.Reset();
	MeshQueue.Reset();
	DirtyChunks.Reset();
	bMeshDispatchQueued = false;
	bRebuildQueued = false;
}

bool UVoxelTerrainSubsystem::IsSpawnNeighborhood(const FSectionKey& Key) const
{
	if (!SpawnColumn) { return true; }
	const FIntPoint Center = SpawnChunk();
	return FMath::Abs(Key.X - Center.X) <= 1 && FMath::Abs(Key.Z - Center.Y) <= 1;
}

FIntPoint UVoxelTerrainSubsystem::SpawnChunk() const
{
	return FIntPoint(FloorDiv(SpawnColumn->X, Side), FloorDiv(SpawnColumn->Y, Side));
}

bool UVoxelTerrainSubsystem::IsInitialMesh(const FSectionKey& Key) const
{
	return !SpawnLocation.IsSet() && IsSpawnNeighborhood(Key);
}

void UVoxelTerrainSubsystem::InitializeFirstLoad()
{
	FirstLoadRequired.Reset();
	FirstLoadKeys.Reset();
	FirstLoadColumns.Reset();
	bFirstLoadDone = false;
	for (const auto& Section : Sections)
	{
		if (!IsSpawnNeighborhood(Section.Key)) { continue; }
		FirstLoadRequired.Add(Section.Key);
		FirstLoadColumns.Add(FIntPoint(Section.Key.X, Section.Key.Z));
		if (!IsSectionReady(Section.Key)) { FirstLoadKeys.Add(Section.Key); }
	}
	FirstLoadTotal = FirstLoadRequired.Num();
}

void UVoxelTerrainSubsystem::TryCompleteFirstLoad()
{
	if (bFirstLoadDone || !FirstLoadKeys.IsEmpty() || !IsFirstLoadReceived()) { return; }
	if (Sections.IsEmpty()) { UE_LOG(LogVoxelTerrain, Warning, TEXT("The world has no sections yet. Run worldgen (see HOWTOSTART.md).")); }
	CompleteFirstLoad();
}

bool UVoxelTerrainSubsystem::IsFirstLoadReceived() const
{
	return SpawnColumn && IsMapDataReady() && AreGroundDataReady(SpawnChunk());
}

float UVoxelTerrainSubsystem::FirstLoadProgress() const
{
	if (!IsFirstLoadReceived()) { return 0.f; }
	return 1.f - static_cast<float>(FirstLoadKeys.Num()) / FMath::Max(FirstLoadTotal, 1);
}

void UVoxelTerrainSubsystem::TrackFirstLoad(const FSectionKey& Key)
{
	if (!IsInitialMesh(Key)) { return; }
	bFirstLoadDone = false;
	FirstLoadRequired.Add(Key);
	FirstLoadKeys.Add(Key);
	FirstLoadColumns.Add(FIntPoint(Key.X, Key.Z));
	FirstLoadTotal = FirstLoadRequired.Num();
}

FText UVoxelTerrainSubsystem::BuildCore(UDbConnection* Connection)
{
	FString Error;
	Core = FVoxelTerrainCore::Create(Connection->Db->DefinitionFile->Iter(), Connection->Db->BlockPalette->Iter(), Error);
	if (!Core)
	{
		UE_LOG(LogVoxelTerrain, Error, TEXT("The server sent a broken definition: %s"), *Error);
		return FText::Format(LOCTEXT("BrokenDefinition", "The server sent a broken definition: {0}"), FText::FromString(Error));
	}
	const FString HomeWorldType = Core->HomeWorldType();
	const TArray<FWorldType> Worlds = Connection->Db->World->Iter();
	const FWorldType* Home = Worlds.FindByPredicate(
		[&HomeWorldType](const FWorldType& World) { return World.WorldType == HomeWorldType; });
	if (!Home)
	{
		UE_LOG(LogVoxelTerrain, Error, TEXT("The server has no %s world."), *HomeWorldType);
		return FText::Format(LOCTEXT("NoWorld", "The server has no {0} world."), FText::FromString(HomeWorldType));
	}
	WorldId = Home->Id;
	GenerationSeed = Home->Seed;
	LoadMaterials();
	return FText::GetEmpty();
}

void UVoxelTerrainSubsystem::BindTileAtlas(UMaterialInstanceDynamic& Target) const
{
	const FVoxelAtlasLayout Layout = Core->AtlasLayout();
	Target.SetTextureParameterValue(TEXT("Tiles"), Atlas);
	Target.SetTextureParameterValue(TEXT("Surfaces"), SurfaceAtlas);
	Target.SetScalarParameterValue(TEXT("TilesPerRow"), Layout.TilesPerRow);
	Target.SetScalarParameterValue(TEXT("TileRows"), Layout.TileRows);
	Target.SetScalarParameterValue(TEXT("TileFill"), Layout.TileFill);
}

void UVoxelTerrainSubsystem::LoadMaterials()
{
	Atlas = Core->CreateAtlasTexture();
	SurfaceAtlas = Core->CreateSurfaceTexture();
	Material = UMaterialInstanceDynamic::Create(LoadMaterialOrDefault(TerrainMaterialPath), this);
	BindTileAtlas(*Material);
	CutoutMaterial = UMaterialInstanceDynamic::Create(LoadMaterialOrDefault(CutoutMaterialPath), this);
	BindTileAtlas(*CutoutMaterial);
	const FVoxelDetailAtlas Detail = Core->CreateDetailAtlas();
	DetailAtlas = Detail.Texture;
	SetDetailParameters(CutoutMaterial, Detail);
	DetailsAtlas = Core->CreateDetailsTexture();
	const FVoxelAtlasLayout DetailsLayout = Core->DetailsLayout();
	DetailsMaterial = UMaterialInstanceDynamic::Create(LoadMaterialOrDefault(DetailsMaterialPath), this);
	DetailsMaterial->SetTextureParameterValue(TEXT("Details"), DetailsAtlas);
	DetailsSurfaceAtlas = Core->CreateDetailsSurfaceTexture();
	DetailsMaterial->SetTextureParameterValue(TEXT("DetailsSurfaces"), DetailsSurfaceAtlas);
	DetailsMaterial->SetScalarParameterValue(TEXT("TilesPerRow"), DetailsLayout.TilesPerRow);
	DetailsMaterial->SetScalarParameterValue(TEXT("TileRows"), DetailsLayout.TileRows);
	DetailsMaterial->SetScalarParameterValue(TEXT("TileFill"), DetailsLayout.TileFill);
	DetailsMaterial->SetScalarParameterValue(TEXT("PatternTexels"), DetailsLayout.PatternTexels);
	DetailDistance = CVarDetailDistance.GetValueOnGameThread() * 100.f;
	DetailsMaterial->SetScalarParameterValue(TEXT("DetailDistance"), DetailDistance);
	LiquidMaterial = UMaterialInstanceDynamic::Create(LoadMaterialOrDefault(LiquidMaterialPath), this);
	BindHorizonCoverage(HorizonCoverage);
	UMaterialInterface* PlantMaterial = LoadMaterialOrDefault(PlantMaterialPath);
	UMaterialInterface* GlowModelMaterial = LoadMaterialOrDefault(GlowModelMaterialPath);
	for (const TPair<uint16, FVoxelSectionMesh>& Plant : Core->GetPlantMeshes())
	{
		UMaterialInterface* KindMaterial = PlantKindMaterial(Plant.Key, PlantMaterial, GlowModelMaterial);
		PlantMeshes.Add(Plant.Key, MakeVoxelPlantMesh(Plant.Value, KindMaterial, this));
		if (const FVoxelSectionMesh* Wall = Core->GetWallMeshes().Find(Plant.Key))
		{
			WallMeshes.Add(Plant.Key, MakeVoxelPlantMesh(*Wall, KindMaterial, this));
		}
	}
	LightBrightness = CVarLightBrightness.GetValueOnGameThread();
}

void UVoxelTerrainSubsystem::BindHorizonCoverage(UTexture2D* Texture)
{
	HorizonCoverage = Texture;
	UMaterialInterface* Targets[] = {Material, CutoutMaterial, DetailsMaterial, LiquidMaterial};
	for (UMaterialInterface* Target : Targets)
	{
		if (auto* Instance = Cast<UMaterialInstanceDynamic>(Target))
		{
			Instance->SetTextureParameterValue(TEXT("DetailedCoverage"), Texture);
		}
	}
}

UMaterialInterface* UVoxelTerrainSubsystem::PlantKindMaterial(uint16 Number, UMaterialInterface* Plant, UMaterialInterface* GlowModel)
{
	const FVoxelBlockLight* Light = Core->GetLights().Find(Number);
	if (!Light) { return Plant; }
	// A lit model (a torch) flickers with its light (UVoxelEffectsSubsystem).
	UMaterialInstanceDynamic* Lit = UMaterialInstanceDynamic::Create(GlowModel, this);
	Lit->SetScalarParameterValue(TEXT("Flicker"), Light->Flicker);
	return Lit;
}

void UVoxelTerrainSubsystem::StoreSection(const FSectionType& Row)
{
	if (Row.WorldId == WorldId && Row.Edited && !bGenerationClearing)
	{
		const FSectionKey Key(Row.ChunkX, Row.Level, Row.ChunkZ);
		Sections.Add(Key, Row.Blocks);
		StoreFacings(Key, Row);
		StoreParts(Key, Row);
		if (Row.Edited) { EditedSections.Add(Key); }
		else { EditedSections.Remove(Key); }
		StoredLevelsByColumn.FindOrAdd(FIntPoint(Row.ChunkX, Row.ChunkZ)).Add(Row.Level);
		HighestLevel = FMath::Max<int32>(HighestLevel, Row.Level);
		const FIntPoint Column(Row.ChunkX, Row.ChunkZ);
		ColumnSurfaces.Remove(Column);
		OnColumnsChanged.Broadcast(FIntRect(Column, Column + FIntPoint(1, 1)));
	}
}

void UVoxelTerrainSubsystem::HandleSectionInsert(const FEventContext& Context, const FSectionType& NewRow)
{
	if (NewRow.WorldId == WorldId && NewRow.Edited && !bGenerationClearing)
	{
		StoreSection(NewRow);
		RequestMeshWithNeighbors(FSectionKey(NewRow.ChunkX, NewRow.Level, NewRow.ChunkZ));
	}
}

void UVoxelTerrainSubsystem::HandleSectionUpdate(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& NewRow)
{
	if (NewRow.WorldId == WorldId) { TellRemovedBlocks(OldRow, NewRow); }
	HandleSectionInsert(Context, NewRow);
}

void UVoxelTerrainSubsystem::TellRemovedBlocks(const FSectionType& OldRow, const FSectionType& NewRow) const
{
	// A player breaks one block at a time; more than this in one change is the world being generated or rebuilt.
	constexpr int32 MostRemoved = 8;
	const TArray<FVoxelRemovedBlock> Removed = FindRemovedBlocks(OldRow, NewRow, MostRemoved + 1);
	if (!Removed.IsEmpty() && Removed.Num() <= MostRemoved) { OnBlocksRemoved.Broadcast(Removed); }
}

void UVoxelTerrainSubsystem::HandleSectionDelete(const FEventContext& Context, const FSectionType& DeletedRow)
{
	// Cleared by the world generator, or unloaded: its cell ended because the player went away.
	if (DeletedRow.WorldId != WorldId || !DeletedRow.Edited) { return; }
	const FSectionKey Key(DeletedRow.ChunkX, DeletedRow.Level, DeletedRow.ChunkZ);
	Sections.Remove(Key);
	SectionFacings.Remove(Key);
	SectionParts.Remove(Key);
	EditedSections.Remove(Key);
	const FIntPoint Column(Key.X, Key.Z);
	ColumnSurfaces.Remove(Column);
	GeneratedColumns.Remove(Column);
	if (Generation) { Generation->Release(Column); }
	if (auto* Levels = StoredLevelsByColumn.Find(Column))
	{
		Levels->Remove(Key.Y);
		if (Levels->IsEmpty()) { StoredLevelsByColumn.Remove(Column); }
	}
	RequestMeshWithNeighbors(Key);
	// A mesh still on its way keeps its version, so it arrives stale and FinishMesh drops it with the version.
	if (!InFlightMeshes.Contains(Key)) { MeshVersions.Remove(Key); }
	OnColumnsChanged.Broadcast(FIntRect(Column, Column + FIntPoint(1, 1)));
}

void UVoxelTerrainSubsystem::RequestMeshWithNeighbors(const FSectionKey& Key)
{
	for (const FIntVector& Step : NeighborSteps)
	{
		if (Sections.Contains(Key + Step))
		{
			RequestMesh(Key + Step);
		}
	}
	RequestMesh(Key);
}

void UVoxelTerrainSubsystem::RequestMesh(const FSectionKey& Key)
{
	const uint32 Version = ++MeshVersions.FindOrAdd(Key);
	if (!Sections.Contains(Key))
	{
		PendingMeshes.Remove(Key);
		ShowMesh(Key, Version, FVoxelCachedSectionMeshes());
		return;
	}
	TrackFirstLoad(Key);
	if (PendingMeshes.Contains(Key)) { return; }
	PendingMeshes.Add(Key);
	if (InFlightMeshes.Contains(Key)) { return; }
	EnqueueMesh(Key);
}

void UVoxelTerrainSubsystem::EnqueueMesh(const FSectionKey& Key)
{
	if (!PendingMeshes.Contains(Key) || QueuedMeshes.Contains(Key)) { return; }
	if (InFlightMeshes.Contains(Key) || !WantsColumn(FIntPoint(Key.X, Key.Z))) { return; }
	const FIntPoint Column(Key.X, Key.Z);
	if (!MeshColumnPriorities.Contains(Column)) { MeshColumnPriorities.Add(Column, ClassifyColumn(Column)); }
	QueuedMeshes.Add(Key);
	MeshQueue.HeapPush(Key, [this](const auto& A, const auto& B) { return MeshBefore(A, B); });
	ScheduleMeshDispatch();
}

void UVoxelTerrainSubsystem::ScheduleMeshDispatch()
{
	if (bMeshDispatchQueued || MeshQueue.IsEmpty() || InFlightMeshes.Num() >= MaxMeshJobs) { return; }
	bMeshDispatchQueued = true;
	MeshDispatchTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UVoxelTerrainSubsystem::DispatchMeshes);
}

void UVoxelTerrainSubsystem::DispatchMeshes()
{
	bMeshDispatchQueued = false;
	if (!Core) { return; }
	RefreshMeshPriorities();
	const double Began = FPlatformTime::Seconds();
	int32 Inspected = 0;
	while (InFlightMeshes.Num() < MaxMeshJobs && !MeshQueue.IsEmpty())
	{
		FSectionKey Key;
		MeshQueue.HeapPop(Key, [this](const auto& A, const auto& B) { return MeshBefore(A, B); }, EAllowShrinking::No);
		QueuedMeshes.Remove(Key);
		DispatchMesh(Key);
		if (DispatchLimitReached(Began, ++Inspected)) { break; }
	}
	ScheduleMeshDispatch();
}

bool UVoxelTerrainSubsystem::DispatchLimitReached(double Began, int32 Launched)
{
	return Launched > 0 && FPlatformTime::Seconds() - Began >= 0.00075;
}

bool UVoxelTerrainSubsystem::DispatchMesh(const FSectionKey& Key)
{
	if (!WantsColumn(FIntPoint(Key.X, Key.Z))) { return false; }
	if (InFlightMeshes.Contains(Key)) { return false; }
	if (!PendingMeshes.Remove(Key)) { return false; }
	if (!Sections.Contains(Key)) { return false; }
	InFlightMeshes.Add(Key);
	++MeshDispatchCounts[ColumnPriority(FIntPoint(Key.X, Key.Z))];
	UE_LOG(LogVoxelTerrain, Verbose, TEXT("Near mesh dispatch: column=%d,%d level=%d priority=%d queued=%d"),
		Key.X, Key.Z, Key.Y, ColumnPriority(FIntPoint(Key.X, Key.Z)), MeshQueue.Num());
	const uint32 Version = MeshVersions.FindRef(Key);
	const uint64 Epoch = TerrainEpoch;
	TWeakObjectPtr<UVoxelTerrainSubsystem> WeakThis(this);
	UE::Tasks::Launch(UE_SOURCE_LOCATION, [WeakThis, CoreRef = Core, Key, Version, Epoch, Blocks = PaddedBlocks(Key), Facings = SectionFacings.FindRef(Key),
		Parts = SectionParts.FindRef(Key)]()
	{
		FVoxelCachedSectionMeshes Mesh = CoreRef->MeshSection(Blocks, Facings, Parts);
		AsyncTask(ENamedThreads::GameThread, [WeakThis, Key, Version, Epoch, Mesh = MoveTemp(Mesh)]() mutable
		{
			if (UVoxelTerrainSubsystem* This = WeakThis.Get())
			{
				if (This->TerrainEpoch == Epoch) { This->FinishMesh(Key, Version, MoveTemp(Mesh)); }
			}
		});
	});
	return true;
}

void UVoxelTerrainSubsystem::FinishMesh(const FSectionKey& Key, uint32 Version, FVoxelCachedSectionMeshes Mesh)
{
	if (!Core) { return; }
	InFlightMeshes.Remove(Key);
	ScheduleMeshDispatch();
	if (!Sections.Contains(Key))
	{
		MeshVersions.Remove(Key);
		return;
	}
	if (WantsColumn(FIntPoint(Key.X, Key.Z))) { ShowMesh(Key, Version, MoveTemp(Mesh)); }
	else { PendingMeshes.Add(Key); }
	EnqueueMesh(Key);
}

void UVoxelTerrainSubsystem::ShowMesh(const FSectionKey& Key, uint32 Version, FVoxelCachedSectionMeshes Mesh)
{
	// A newer mesh for this section is already on its way; this one is stale.
	if (MeshVersions.FindRef(Key) != Version) { return; }
	ApplyMesh(Key, MoveTemp(Mesh));
	FinishFirstLoad(Key);
}

void UVoxelTerrainSubsystem::ApplyMesh(const FSectionKey& Key, FVoxelCachedSectionMeshes Mesh)
{
	if (Mesh.IsEmpty())
	{
		SectionMeshes.Remove(Key);
	}
	else
	{
		const FVoxelCachedSectionMeshes& Stored = SectionMeshes.Add(Key, MoveTemp(Mesh));
		UE_LOG(LogVoxelTerrain, Verbose, TEXT("Near mesh cache: section %d,%d,%d, vertices %lld, canonical %lld bytes"),
			Key.X, Key.Y, Key.Z, Stored.VertexCount(), Stored.Bytes());
	}
	MarkChunk(FIntPoint(Key.X, Key.Z));
}

FIntPoint UVoxelTerrainSubsystem::WorkOrigin() const
{
	if (!bFirstLoadDone && SpawnColumn) { return SpawnChunk(); }
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player) { return FIntPoint::ZeroValue; }
	FVector Location;
	FRotator Rotation;
	Player->GetPlayerViewPoint(Location, Rotation);
	const double Span = Side * FVoxelTerrainCore::BlockSize;
	return FIntPoint(FMath::FloorToInt(Location.X / Span), FMath::FloorToInt(Location.Y / Span));
}

void UVoxelTerrainSubsystem::ReprioritizeMeshes()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelNearMeshPriority);
	const FIntPoint Origin = WorkOrigin();
	const bool bMoved = MeshQueueOrigin != Origin;
	MeshQueueOrigin = Origin;
	RefreshMeshView();
	const bool bChanged = CacheColumnPriorities();
	if (!bMoved && !bChanged) { return; }
	MeshQueue.Heapify([this](const auto& A, const auto& B) { return MeshBefore(A, B); });
}

bool UVoxelTerrainSubsystem::MeshBefore(const FSectionKey& A, const FSectionKey& B) const
{
	const bool AInitial = IsInitialMesh(A);
	const bool BInitial = IsInitialMesh(B);
	if (AInitial != BInitial) { return AInitial; }
	if (A.X != B.X || A.Z != B.Z) { return ColumnBefore(FIntPoint(A.X, A.Z), FIntPoint(B.X, B.Z)); }
	return A.Y > B.Y;
}

void UVoxelTerrainSubsystem::MarkChunk(const FIntPoint& Chunk)
{
	// A column outside the detail work has no actor; it is redrawn once wanted again (ResumeColumn).
	if (!WantsColumn(Chunk)) { return; }
	DirtyChunks.Add(Chunk);
	ScheduleRebuild();
}

void UVoxelTerrainSubsystem::ScheduleRebuild()
{
	if (!bFirstLoadDone || bRebuildQueued || DirtyChunks.IsEmpty()) { return; }
	if (!HasReadyDirtyColumn()) { return; }
	bRebuildQueued = true;
	RebuildTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &UVoxelTerrainSubsystem::RebuildDirtyChunks);
}

void UVoxelTerrainSubsystem::RebuildDirtyChunks()
{
	bRebuildQueued = false;
	if (!Core) { return; }
	const double Began = FPlatformTime::Seconds();
	RefreshMeshPriorities();
	TArray<FIntPoint> Chunks = DirtyChunks.Array();
	Chunks.RemoveAll([this](const auto& Chunk) { return !WantsColumn(Chunk); });
	Chunks.Sort([this](const auto& A, const auto& B) { return ColumnBefore(A, B); });
	for (const FIntPoint& Chunk : Chunks)
	{
		if (!IsColumnReady(Chunk)) { continue; }
		DirtyChunks.Remove(Chunk);
		RebuildChunk(Chunk);
		if (FPlatformTime::Seconds() - Began >= 0.0015) { break; }
	}
	TryPlacePlayer();
	ScheduleRebuild();
}

bool UVoxelTerrainSubsystem::IsColumnReady(const FIntPoint& Chunk) const
{
	for (int32 Level = 0; Level <= HighestLevel; ++Level)
	{
		const FSectionKey Key(Chunk.X, Level, Chunk.Y);
		if (!Sections.Contains(Key)) { continue; }
		if (!IsSectionReady(Key)) { return false; }
	}
	return true;
}

bool UVoxelTerrainSubsystem::IsSectionReady(const FSectionKey& Key) const
{
	if (!MeshVersions.Contains(Key)) { return false; }
	return !PendingMeshes.Contains(Key) && !InFlightMeshes.Contains(Key);
}

void UVoxelTerrainSubsystem::RebuildChunk(const FIntPoint& Chunk)
{
	const FVoxelChunkMeshes Merged = MergeColumn(Chunk);
	TellEffectSpots(Chunk, Merged.EffectSpots);
	if (Merged.IsEmpty())
	{
		TObjectPtr<AVoxelChunkActor> Removed;
		if (ChunkActors.RemoveAndCopyValue(Chunk, Removed) && Removed)
		{
			Removed->Destroy();
		}
		return;
	}
	AVoxelChunkActor* Actor = FindOrSpawnActor(Chunk);
	Actor->ShowMesh(Merged, {Material, CutoutMaterial, DetailsMaterial, LiquidMaterial}, CollisionColumns.Contains(Chunk));
	Actor->ShowPlants(Merged.Plants, PlantMeshes, WallMeshes);
	Actor->ShowLights(Merged.Lights, Core->GetLights(), LightBrightness);
	UpdateRayTracing(*Actor);
	// The horizon hides detailed chunks it draws itself (SetDetailView); the ground stays solid either way.
	Actor->SetActorHiddenInGame(!IsDetailVisible(Chunk));
}

FVoxelChunkMeshes UVoxelTerrainSubsystem::MergeColumn(const FIntPoint& Chunk) const
{
	const double SectionSize = Side * FVoxelTerrainCore::BlockSize;
	FVoxelChunkMeshes Merged;
	const int32 BandSections = FMath::Clamp(CVarMeshBandSections.GetValueOnGameThread(), 1, HighestLevel + 1);
	Merged.Bands.SetNum(FMath::DivideAndRoundUp(HighestLevel + 1, BandSections));
	for (int32 Level = 0; Level <= HighestLevel; ++Level)
	{
		if (const FVoxelCachedSectionMeshes* Section = SectionMeshes.Find(FSectionKey(Chunk.X, Level, Chunk.Y)))
		{
			const FVector Offset(0.0, 0.0, Level * SectionSize);
			FVoxelChunkMeshBand& Band = Merged.Bands[Level / BandSections];
			Section->Solid.AppendTo(Band.Solid, Offset);
			Section->Cutout.AppendTo(Band.Cutout, Offset);
			Section->Lit.AppendTo(Merged.Lit, Offset);
			Section->Details.AppendTo(Merged.Details, Offset);
			Section->Liquid.AppendTo(Band.Liquid, Offset);
			const FIntVector Up(0, Level * Side, 0);
			for (const FVoxelBlockSpot& Plant : Section->Plants)
			{
				Merged.Plants.Add({Plant.Number, Plant.Block + Up, Plant.Facing});
			}
			for (const FVoxelBlockSpot& Light : Section->Lights)
			{
				Merged.Lights.Add({Light.Number, Light.Block + Up, Light.Facing});
			}
			for (const FVoxelEffectSpot& Spot : Section->EffectSpots)
			{
				Merged.EffectSpots.Add({Spot.Number, Spot.Block + Up, Spot.bAirBelow, Spot.Facing});
			}
		}
	}
	return Merged;
}

void UVoxelTerrainSubsystem::TellEffectSpots(const FIntPoint& Chunk, const TArray<FVoxelEffectSpot>& ColumnSpots) const
{
	const FIntVector Corner(Chunk.X * Side, 0, Chunk.Y * Side);
	TArray<FVoxelEffectSpot> Spots;
	Spots.Reserve(ColumnSpots.Num());
	for (const FVoxelEffectSpot& Spot : ColumnSpots)
	{
		Spots.Add({Spot.Number, Corner + Spot.Block, Spot.bAirBelow, Spot.Facing});
	}
	OnEffectSpotsChanged.Broadcast(Chunk, Spots);
}

double UVoxelTerrainSubsystem::FloorBelow(const FVector& Point) const
{
	// Under a tree, the ground is far below the column's top: walk down from the point. A particle may start
	// inside the block playing it (a leaf inside its leaves), so the walk starts with the block below.
	constexpr int32 Deepest = 64;
	const int32 Top = FMath::FloorToInt(Point.Y) - 1;
	for (int32 Y = Top; Y > Top - Deepest; --Y)
	{
		const uint16 Number = BlockAt(FIntVector(FMath::FloorToInt(Point.X), Y, FMath::FloorToInt(Point.Z)));
		if (IsSolid(Number) || (Number != 0 && Core->IsLiquid(Number))) { return Y + 1.0; }
	}
	return Point.Y - Deepest;
}

void UVoxelTerrainSubsystem::ForEachFlickeringLight(const FVector& Center, double Radius, TFunctionRef<void(UPointLightComponent&, float, float)> Visit) const
{
	const double SectionSize = Side * FVoxelTerrainCore::BlockSize;
	const FIntPoint Low(FMath::FloorToInt((Center.X - Radius) / SectionSize), FMath::FloorToInt((Center.Y - Radius) / SectionSize));
	const FIntPoint High(FMath::FloorToInt((Center.X + Radius) / SectionSize), FMath::FloorToInt((Center.Y + Radius) / SectionSize));
	for (int32 X = Low.X; X <= High.X; ++X)
	{
		for (int32 Z = Low.Y; Z <= High.Y; ++Z)
		{
			const TObjectPtr<AVoxelChunkActor>* Actor = ChunkActors.Find(FIntPoint(X, Z));
			if (Actor && *Actor) { (*Actor)->ForEachFlickeringLight(Visit); }
		}
	}
}

AVoxelChunkActor* UVoxelTerrainSubsystem::FindOrSpawnActor(const FIntPoint& Chunk)
{
	if (const TObjectPtr<AVoxelChunkActor>* Existing = ChunkActors.Find(Chunk); Existing && *Existing)
	{
		return Existing->Get();
	}
	const double SectionSize = Side * FVoxelTerrainCore::BlockSize;
	AVoxelChunkActor* Actor = GetWorld()->SpawnActor<AVoxelChunkActor>(FVector(Chunk.X, Chunk.Y, 0.0) * SectionSize, FRotator::ZeroRotator);
	Actor->SetDetailDistance(DetailDistance);
	ChunkActors.Add(Chunk, Actor);
	return Actor;
}

void UVoxelTerrainSubsystem::UpdateRayTracing(AVoxelChunkActor& Actor) const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player) { return; }
	FVector Location;
	FRotator Rotation;
	Player->GetPlayerViewPoint(Location, Rotation);
	Actor.SetRayTracingView(Location, RayTracingDistance, CVarDetailsRayTracing.GetValueOnGameThread());
}

void UVoxelTerrainSubsystem::ShowDetailsDebug() const
{
	// An unchanged value sends nothing to the render thread.
	if (DetailsMaterial) { DetailsMaterial->SetScalarParameterValue(TEXT("DetailsDebug"), CVarDetailsDebug.GetValueOnGameThread()); }
}

bool UVoxelTerrainSubsystem::IsDetailVisible(const FIntPoint& Chunk) const
{
	if (DetailHeldColumns.Contains(Chunk)) { return true; }
	if (!DetailCenter) { return true; }
	return IsInsideDetailRange(Chunk, *DetailCenter, DetailRadius);
}

bool UVoxelTerrainSubsystem::IsInsideDetailRange(const FIntPoint& Chunk, const FVector& Center, double Radius) const
{
	const double Span = Side * FVoxelTerrainCore::BlockSize;
	const FBox Bounds(FVector(Chunk.X * Span, Chunk.Y * Span, 0.0),
		FVector((Chunk.X + 1) * Span, (Chunk.Y + 1) * Span, (HighestLevel + 1) * Span));
	return Bounds.ComputeSquaredDistanceToPoint(Center) <= FMath::Square(FMath::Max(Radius, 0.0));
}

void UVoxelTerrainSubsystem::SetDetailView(const FVector& Center, double Radius, const TSet<FIntPoint>& HoldColumns)
{
	DetailCenter = Center;
	DetailRadius = FMath::Max(Radius, 0.0);
	DetailHeldColumns = HoldColumns;
	RefreshDetailWork();
	for (const auto& Pair : ChunkActors)
	{
		Pair.Value->SetActorHiddenInGame(!IsDetailVisible(Pair.Key));
	}
}

void UVoxelTerrainSubsystem::GetRenderedChunks(TSet<FIntPoint>& Out) const
{
	Out.Reset();
	for (const auto& Pair : ChunkActors)
	{
		if (IsValid(Pair.Value) && !Pair.Value->IsHidden()) { Out.Add(Pair.Key); }
	}
}

void UVoxelTerrainSubsystem::LogWorkStats() const
{
	UE_LOG(LogVoxelTerrain, Log, TEXT("Detail workload: raw=%d columns=%d wanted=%d pending=%d queued=%d inflight=%d dirty=%d meshes=%d uploaded=%d"),
		Sections.Num(), StoredLevelsByColumn.Num(), WantedMeshColumns.Num(), PendingMeshes.Num(), QueuedMeshes.Num(),
		InFlightMeshes.Num(), DirtyChunks.Num(), SectionMeshes.Num(), ChunkActors.Num());
	UE_LOG(LogVoxelTerrain, Log, TEXT("Near scheduling: view_priority=%d dispatches=%lld,%lld,%lld,%lld"),
		bViewPriority, MeshDispatchCounts[0], MeshDispatchCounts[1], MeshDispatchCounts[2], MeshDispatchCounts[3]);
}

void UVoxelTerrainSubsystem::FinishFirstLoad(const FSectionKey& Key)
{
	if (FirstLoadKeys.Remove(Key) > 0) { TryCompleteFirstLoad(); }
}

void UVoxelTerrainSubsystem::CompleteFirstLoad()
{
	RebuildInitialColumns();
	bFirstLoadDone = true;
	ReprioritizeMeshes();
	ScheduleRebuild();
	UE_LOG(LogVoxelTerrain, Log, TEXT("Terrain ready: %d sections in %d chunk columns"), SectionMeshes.Num(), ChunkActors.Num());
	TryPlacePlayer();
}

void UVoxelTerrainSubsystem::RebuildInitialColumns()
{
	for (const FIntPoint& Chunk : FirstLoadColumns)
	{
		if (!DirtyChunks.Remove(Chunk)) { continue; }
		RebuildChunk(Chunk);
	}
}

FVoxelTerrainLoad UVoxelTerrainSubsystem::GetLoad() const
{
	using EStage = FVoxelTerrainLoad::EStage;
	FVoxelTerrainLoad Load;
	if (!StartProblem.IsEmpty())
	{
		Load.Stage = EStage::Failed;
		Load.Problem = StartProblem;
	}
	else if (!bStarted)
	{
		Load.Stage = EStage::Connecting;
		Load.Problem = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetProblem();
	}
	else if (!bFirstLoadDone)
	{
		Load.Stage = EStage::Loading;
		Load.Progress = FirstLoadProgress();
	}
	else if (!SpawnLocation)
	{
		Load.Stage = EStage::WaitingForSpawn;
		Load.Progress = 1.f;
		Load.Problem = SpawnColumn
			? LOCTEXT("NoGroundAtSpawn", "Waiting for the ground at spawn. Is worldgen running?")
			: LOCTEXT("NoSpawn", "The world has no spawn yet. Run worldgen (see HOWTOSTART.md).");
	}
	else
	{
		Load.Stage = EStage::Ready;
		Load.Progress = 1.f;
	}
	return Load;
}

void UVoxelTerrainSubsystem::StoreFacings(const FSectionKey& Key, const FSectionType& Row)
{
	if (Row.Facings.IsEmpty())
	{
		SectionFacings.Remove(Key);
		return;
	}
	TArray<EFacingType>& Facings = SectionFacings.Add(Key);
	Facings.Init(EFacingType::Up, Side * Side * Side);
	for (const FCellFacingType& Entry : Row.Facings)
	{
		if (Facings.IsValidIndex(Entry.Cell)) { Facings[Entry.Cell] = Entry.Facing; }
	}
}

void UVoxelTerrainSubsystem::StoreParts(const FSectionKey& Key, const FSectionType& Row)
{
	if (Row.Parts.IsEmpty())
	{
		SectionParts.Remove(Key);
		return;
	}
	TArray<uint16>& Parts = SectionParts.Add(Key);
	Parts.Init(0, Side * Side * Side);
	for (const FCellPartType& Entry : Row.Parts)
	{
		if (Parts.IsValidIndex(Entry.Cell)) { Parts[Entry.Cell] = Entry.Part; }
	}
}

TArray<uint16> UVoxelTerrainSubsystem::PaddedBlocks(const FSectionKey& Key) const
{
	TArray<uint16> Blocks;
	Blocks.SetNumZeroed(Padded * Padded * Padded);
	const TArray<uint16>& Center = Sections.FindChecked(Key);
	for (int32 Y = 0; Y < Side; ++Y)
	{
		for (int32 Z = 0; Z < Side; ++Z)
		{
			for (int32 X = 0; X < Side; ++X)
			{
				Blocks[BlockIndex(X + 1, Y + 1, Z + 1, Padded)] = Center[BlockIndex(X, Y, Z, Side)];
			}
		}
	}
	for (const FIntVector& Step : NeighborSteps)
	{
		if (const TArray<uint16>* Neighbor = Sections.Find(Key + Step))
		{
			CopyTouchingLayer(*Neighbor, Step, Blocks);
		}
	}
	return Blocks;
}

void UVoxelTerrainSubsystem::HandleSpawnInsert(const FEventContext& Context, const FWorldSpawnType& NewRow)
{
	UseSpawn(NewRow);
}

void UVoxelTerrainSubsystem::HandleSpawnUpdate(const FEventContext& Context, const FWorldSpawnType& OldRow, const FWorldSpawnType& NewRow)
{
	UseSpawn(NewRow);
}

void UVoxelTerrainSubsystem::UseSpawn(const FWorldSpawnType& Row)
{
	// The world generator picks spawn (dry, gentle ground) and records it; the ground may arrive after it.
	if (Row.WorldId == WorldId && !SpawnLocation)
	{
		SpawnColumn = FIntPoint(static_cast<int32>(Row.X), static_cast<int32>(Row.Z));
		InitializeFirstLoad();
		ReprioritizeMeshes();
		TryCompleteFirstLoad();
	}
}

FString UVoxelTerrainSubsystem::GetWorldType() const
{
	return Core ? Core->HomeWorldType() : FString();
}

uint16 UVoxelTerrainSubsystem::BlockAt(const FIntVector& Block) const
{
	const FSectionKey Key(FloorDiv(Block.X, Side), FloorDiv(Block.Y, Side), FloorDiv(Block.Z, Side));
	const TArray<uint16>* Section = Sections.Find(Key);
	if (!Section)
	{
		return 0;
	}
	return (*Section)[BlockIndex(FloorMod(Block.X, Side), FloorMod(Block.Y, Side), FloorMod(Block.Z, Side), Side)];
}

EFacingType UVoxelTerrainSubsystem::FacingAt(const FIntVector& Block) const
{
	const TArray<EFacingType>* Facings = SectionFacings.Find(FSectionKey(FloorDiv(Block.X, Side), FloorDiv(Block.Y, Side), FloorDiv(Block.Z, Side)));
	return Facings ? (*Facings)[BlockIndex(FloorMod(Block.X, Side), FloorMod(Block.Y, Side), FloorMod(Block.Z, Side), Side)] : EFacingType::Up;
}

uint16 UVoxelTerrainSubsystem::PartAt(const FIntVector& Block) const
{
	const TArray<uint16>* Parts = SectionParts.Find(FSectionKey(FloorDiv(Block.X, Side), FloorDiv(Block.Y, Side), FloorDiv(Block.Z, Side)));
	return Parts ? (*Parts)[BlockIndex(FloorMod(Block.X, Side), FloorMod(Block.Y, Side), FloorMod(Block.Z, Side), Side)] : 0;
}

FIntVector UVoxelTerrainSubsystem::OriginOf(const FIntVector& Block) const
{
	const uint16 Part = PartAt(Block);
	return Part == 0 || !Core ? Block : Block - Core->PartOffset(BlockAt(Block), FacingAt(Block), Part);
}

bool UVoxelTerrainSubsystem::IsAimedAt(const FIntVector& Block, const FVector& Start, const FVector& Direction) const
{
	if (!Core) { return false; }
	// Every cell of a block holds its number and facing; its model is drawn from the cell it was placed in.
	const uint16 Number = BlockAt(Block);
	const EFacingType Facing = FacingAt(Block);
	const FIntVector Origin = OriginOf(Block);
	const int32 Turns = FVoxelFacing::PlantTurns(Number, Origin, Facing, Core->Parts(Number) == 1);
	return Core->AimHits(Number, Facing, Turns, Start - FVector(Origin), Direction);
}

FBox UVoxelTerrainSubsystem::AimBox(const FIntVector& Block) const
{
	if (!Core) { return FBox(FVector::ZeroVector, FVector::OneVector).ShiftBy(FVector(Block)); }
	const uint16 Number = BlockAt(Block);
	const EFacingType Facing = FacingAt(Block);
	const FIntVector Origin = OriginOf(Block);
	const int32 Turns = FVoxelFacing::PlantTurns(Number, Origin, Facing, Core->Parts(Number) == 1);
	return Core->AimBox(Number, Facing, Turns).ShiftBy(FVector(Origin));
}

FVoxelBlockState UVoxelTerrainSubsystem::ReadBlockState(const FIntVector& Block) const
{
	const FSectionKey Key(FloorDiv(Block.X, Side), FloorDiv(Block.Y, Side), FloorDiv(Block.Z, Side));
	FVoxelBlockState State;
	if (Sections.Contains(Key)) { State.bEdited = EditedSections.Contains(Key); }
	if (const TArray<EFacingType>* Facings = SectionFacings.Find(Key))
	{
		State.Facing = (*Facings)[BlockIndex(FloorMod(Block.X, Side), FloorMod(Block.Y, Side), FloorMod(Block.Z, Side), Side)];
	}
	State.Part = PartAt(Block);
	return State;
}

FVoxelCellLight UVoxelTerrainSubsystem::ReadLight(const FIntVector& Cell) const
{
	FVoxelCellLight Light;
	Light.bOpenSky = IsOpenSky(Cell);
	// A block light reaches at most a section's width, so only the 27 sections around the cell's own can hold one reaching it.
	const FSectionKey Center(FloorDiv(Cell.X, Side), FloorDiv(Cell.Y, Side), FloorDiv(Cell.Z, Side));
	for (int32 Step = 0; Step < 27; ++Step)
	{
		const FIntVector Around(Step % 3 - 1, Step / 3 % 3 - 1, Step / 9 - 1);
		Light.Block = FMath::Max(Light.Block, BlockLightFrom(Center + Around, Cell));
	}
	return Light;
}

bool UVoxelTerrainSubsystem::IsOpenSky(const FIntVector& Cell) const
{
	const TOptional<FVoxelColumnSurface> Column = SampleColumn(Cell.X, Cell.Z);
	if (!Column) { return true; }
	// As in Minecraft, the sky's light passes leaves and other see-through blocks: only an opaque block up to the column's top covers the cell.
	for (int32 Y = Cell.Y; Y < Column->SolidHeight; ++Y)
	{
		if (IsOpaqueAt(FIntVector(Cell.X, Y, Cell.Z))) { return false; }
	}
	return true;
}

bool UVoxelTerrainSubsystem::IsOpaqueAt(const FIntVector& Block) const
{
	const uint16 Number = BlockAt(Block);
	return IsSolid(Number) && !Core->IsSeeThrough(Number);
}

int32 UVoxelTerrainSubsystem::BlockLightFrom(const FSectionKey& Key, const FIntVector& Cell) const
{
	const FVoxelCachedSectionMeshes* Meshes = SectionMeshes.Find(Key);
	if (!Meshes || !Core) { return 0; }
	int32 Strongest = 0;
	for (const FVoxelBlockSpot& Spot : Meshes->Lights)
	{
		const FVoxelBlockLight* Light = Core->GetLights().Find(Spot.Number);
		const double Distance = FVector(Key * Side + Spot.Block - Cell).Size();
		Strongest = FMath::Max(Strongest, Light ? FMath::FloorToInt32(Light->Level - Distance) : 0);
	}
	return Strongest;
}

bool UVoxelTerrainSubsystem::IsLiquidAt(const FVector& Location) const
{
	// Unreal's X, Y, Z are the world's x, z and height.
	const double Size = FVoxelTerrainCore::BlockSize;
	const FIntVector Block(FMath::FloorToInt(Location.X / Size), FMath::FloorToInt(Location.Z / Size), FMath::FloorToInt(Location.Y / Size));
	return Core && Core->IsLiquid(BlockAt(Block));
}

void UVoxelTerrainSubsystem::TryPlacePlayer()
{
	if (!CanPlacePlayer()) { return; }
	const TOptional<FVoxelColumnSurface> Ground = SampleColumn(SpawnColumn->X, SpawnColumn->Y);
	if (Ground && Ground->SolidHeight > 0)
	{
		SpawnLocation = FVector(SpawnColumn->X + 0.5, SpawnColumn->Y + 0.5, Ground->SolidHeight) * FVoxelTerrainCore::BlockSize;
	}
}

bool UVoxelTerrainSubsystem::CanPlacePlayer() const
{
	if (!bFirstLoadDone || !SpawnColumn || SpawnLocation) { return false; }
	return IsGroundReady(FVector(SpawnColumn->X, 0.0, SpawnColumn->Y));
}

bool UVoxelTerrainSubsystem::IsGroundReady(const FVector& Feet) const
{
	const FIntPoint Center(FloorDiv(FMath::FloorToInt(Feet.X), Side), FloorDiv(FMath::FloorToInt(Feet.Z), Side));
	return AreGroundDataReady(Center) && AreGroundColumnsReady(Center);
}

bool UVoxelTerrainSubsystem::AreGroundColumnsReady(const FIntPoint& Center) const
{
	for (int32 Z = -1; Z <= 1; ++Z)
	{
		for (int32 X = -1; X <= 1; ++X)
		{
			const FIntPoint Column = Center + FIntPoint(X, Z);
			if (!IsColumnReady(Column) || DirtyChunks.Contains(Column)) { return false; }
		}
	}
	return true;
}

FVector UVoxelTerrainSubsystem::LiftOutOfGround(const FVector& Feet, float Width, float Height) const
{
	FVector Lifted = Feet;
	while (Lifted.Y < (HighestLevel + 1) * Side && IsBodyBlocked(Lifted, Width, Height))
	{
		Lifted.Y = FMath::FloorToDouble(Lifted.Y) + 1.0;
	}
	return Lifted;
}

bool UVoxelTerrainSubsystem::IsBodyBlocked(const FVector& Feet, float Width, float Height) const
{
	// The blocks the hitbox overlaps, as the server's body_fits counts them.
	const double Half = Width / 2.0;
	const FIntVector Low(FMath::FloorToInt(Feet.X - Half), FMath::FloorToInt(Feet.Y), FMath::FloorToInt(Feet.Z - Half));
	const FIntVector High(FMath::CeilToInt(Feet.X + Half), FMath::CeilToInt(Feet.Y + Height), FMath::CeilToInt(Feet.Z + Half));
	for (int32 X = Low.X; X < High.X; ++X)
	{
		for (int32 Y = Low.Y; Y < High.Y; ++Y)
		{
			for (int32 Z = Low.Z; Z < High.Z; ++Z)
			{
				if (IsSolid(BlockAt(FIntVector(X, Y, Z)))) { return true; }
			}
		}
	}
	return false;
}

bool UVoxelTerrainSubsystem::IsSolid(uint16 Block) const
{
	return Block != 0 && !Core->IsPlant(Block) && !Core->IsLiquid(Block);
}

UStaticMesh* UVoxelTerrainSubsystem::GetPlantMesh(uint16 Number) const
{
	const TObjectPtr<UStaticMesh>* Mesh = PlantMeshes.Find(Number);
	return Mesh ? Mesh->Get() : nullptr;
}

TOptional<FVoxelColumnSurface> UVoxelTerrainSubsystem::SampleColumn(int32 X, int32 Z) const
{
	const int32 ChunkX = FloorDiv(X, Side), ChunkZ = FloorDiv(Z, Side);
	if (!IsColumnLoaded(FIntPoint(ChunkX, ChunkZ))) { return {}; }
	const int32 LocalX = FloorMod(X, Side), LocalZ = FloorMod(Z, Side);
	if (const auto* Cached = ColumnSurfaces.Find(FIntPoint(ChunkX, ChunkZ))) { return (*Cached)[LocalX + Side * LocalZ]; }
	TOptional<FVoxelColumnSurface> Surface;
	for (int32 Level = HighestLevel; Level >= 0; --Level)
	{
		const TArray<uint16>* Section = Sections.Find(FSectionKey(ChunkX, Level, ChunkZ));
		if (!Section)
		{
			continue;
		}
		FVoxelColumnSurface& Found = Surface ? *Surface : Surface.Emplace();
		ScanSection(Found, *Section, Level, FIntPoint(LocalX, LocalZ));
		if (Found.SolidHeight > 0)
		{
			break;
		}
	}
	return Surface;
}

TOptional<double> UVoxelTerrainSubsystem::GroundHeight(const FVector& Point) const
{
	const TOptional<FVoxelColumnSurface> Column = SampleColumn(
		FMath::FloorToInt32(Point.X / FVoxelTerrainCore::BlockSize), FMath::FloorToInt32(Point.Y / FVoxelTerrainCore::BlockSize));
	if (!Column || Column->SolidHeight == 0) { return {}; }
	return FMath::Max(Column->SolidHeight, Column->LiquidHeight) * FVoxelTerrainCore::BlockSize;
}

void UVoxelTerrainSubsystem::ScanSection(FVoxelColumnSurface& Surface, const TArray<uint16>& Section, int32 Level, const FIntPoint& Local) const
{
	for (int32 LocalY = Side - 1; LocalY >= 0 && Surface.SolidHeight == 0; --LocalY)
	{
		TakeHighest(Surface, Section[BlockIndex(Local.X, LocalY, Local.Y, Side)], Level * Side + LocalY + 1);
	}
}

void UVoxelTerrainSubsystem::TakeHighest(FVoxelColumnSurface& Surface, uint16 Block, int32 Height) const
{
	// Plants (grass, flowers) stand on the ground; they are not its surface.
	if (Block == 0 || Core->IsPlant(Block))
	{
		return;
	}
	const bool bLiquid = Core->IsLiquid(Block);
	int32& Top = bLiquid ? Surface.LiquidHeight : Surface.SolidHeight;
	if (Top == 0)
	{
		Top = Height;
		(bLiquid ? Surface.Liquid : Surface.Solid) = Block;
	}
}

#undef LOCTEXT_NAMESPACE
