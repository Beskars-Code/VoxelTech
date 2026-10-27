#include "Horizon/VoxelHorizonSubsystem.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Hash/CityHash.h"
#include "HAL/IConsoleManager.h"
#include "Horizon/Cache/VoxelHorizonCache.h"
#include "Horizon/HandOff/VoxelHorizonHandOff.h"
#include "Horizon/Rendering/VoxelHorizonComponent.h"
#include "Horizon/Tiles/VoxelHorizonTiles.h"
#include "Horizon/VoxelHorizonActor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "MaterialShared.h"
#include "Serialization/MemoryWriter.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "ModuleBindings/Tables/DefinitionFileTable.g.h"
#include "ModuleBindings/Tables/SectionTable.g.h"
#include "ModuleBindings/Tables/WorldTable.g.h"
#include "Sky/VoxelSkySubsystem.h"
#include "Terrain/VoxelTerrainSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	TAutoConsoleVariable<int32> Enabled(TEXT("voxel.Horizon"), 1, TEXT("Draw far terrain (the horizon)."));
	TAutoConsoleVariable<float> Range(TEXT("voxel.Horizon.Distance"), 8000.f,
		TEXT("How far far terrain reaches, in meters, farther when the camera is high enough to see past it. Zero reaches the whole world, with no distance fog."));
	TAutoConsoleVariable<float> PixelError(TEXT("voxel.Horizon.PixelError"), 2.f,
		TEXT("How many pixels of a 1080p screen a far terrain cell may cover before its tile splits into finer ones (1..32). Smaller draws more detail and builds more tiles."));
	TAutoConsoleVariable<float> DetailRange(TEXT("voxel.Horizon.DetailDistance"), 384.f, TEXT("Radius of near (detailed) terrain in meters (60..750)."));
	TAutoConsoleVariable<float> PlanetRadius(TEXT("voxel.Horizon.PlanetRadius"), 150000.f,
		TEXT("Radius in meters of the planet far terrain curves around past near terrain, so land sinks below the horizon. Zero keeps it flat."));
	TAutoConsoleVariable<int32> ShowStats(TEXT("voxel.Horizon.Stats"), 0,
		TEXT("Shows far terrain's tiles on screen: wanted, drawn, queued, building, resident and built, and the workers."));
	TAutoConsoleVariable<int32> Workers(TEXT("voxel.Horizon.Workers"), 0,
		TEXT("Far tiles built at once (1..32); 0, the default, uses half the logical cores."));
	TAutoConsoleVariable<int32> Samples(TEXT("voxel.Horizon.Samples"), 1,
		TEXT("Generator columns read along each side of a far cell (1..4). More catch thin features (trees, ridges) better and build slower."));
	TAutoConsoleVariable<int32> SurfaceSamples(TEXT("voxel.Horizon.SurfaceSamples"), 1,
		TEXT("Top surfaces read along each side of a coarse far cell besides its full columns (1..4; 1 reads none). More make distant land less speckled and build a little slower."));
	TAutoConsoleVariable<int32> CacheMiB(TEXT("voxel.Horizon.CacheMiB"), 256,
		TEXT("Resident far-tile buffer budget in MiB (32..384), including surface metadata. Allocations grow in powers of two. Tiles the camera no longer wants go first."));
	TAutoConsoleVariable<float> SeamPull(TEXT("voxel.Horizon.SeamPull"), 0.f,
		TEXT("How far far terrain moves toward the camera, as a share of its distance (0..0.03), so it wins over coincident near faces where it fades in."));
	constexpr int32 SectionSide = 15;
	constexpr int32 SectionVolume = SectionSide * SectionSide * SectionSide;
	/** The camera moves this many blocks before far terrain is chosen again, at most every ReselectSeconds; when only new
	 *  tiles came in (which may split), every RefineSeconds: a selection over tens of thousands of tiles takes about 10 ms
	 *  of game thread, and refining needs no faster pace. */
	constexpr double ReselectBlocks = 4.0;
	constexpr double ReselectSeconds = 0.1;
	constexpr double RefineSeconds = 0.5;
	/** The screen width far terrain's detail is measured on: a far cell may cover voxel.Horizon.PixelError pixels of a
	 *  1080p screen, so a bigger screen sees the same tiles instead of four times as many at 4K. */
	constexpr double DetailScreenWidth = 1920.0;

	void StoreEditProfile(FVoxelHorizonEditedSection& Section, const FSectionType& Row)
	{
		Section.Facings.Init(static_cast<uint8>(EFacingType::Up), SectionVolume);
		for (const FCellFacingType& Entry : Row.Facings)
		{
			if (Section.Facings.IsValidIndex(Entry.Cell)) { Section.Facings[Entry.Cell] = static_cast<uint8>(Entry.Facing); }
		}
		Section.Parts.Init(0, SectionVolume);
		for (const FCellPartType& Entry : Row.Parts)
		{
			if (Section.Parts.IsValidIndex(Entry.Cell)) { Section.Parts[Entry.Cell] = Entry.Part; }
		}
		TArray<uint8> Bytes;
		FMemoryWriter Archive(Bytes);
		Archive << Section.Blocks << Section.Facings << Section.Parts;
		Section.Hash = CityHash64(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
	}

	UDbConnection* Connection(UWorld* World)
	{
		return World->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	}

	/** Unreal centimeters to the bridge's blocks: x east, y up, z south. */
	FVector ToBlocks(const FVector& Location)
	{
		return FVector(Location.X / 100.0, Location.Z / 100.0, Location.Y / 100.0);
	}

	bool ShadersCompiled(FMaterialResource* Resource)
	{
		return Resource && Resource->GetGameThreadShaderMap() && Resource->IsGameThreadShaderMapComplete();
	}

	/** Whether the material's shaders are compiled for the platform; in the editor, asks for the missing ones. */
	bool MaterialReady(UMaterialInterface* Material, EShaderPlatform Platform)
	{
		FMaterialResource* Resource = Material ? Material->GetMaterialResource(Platform) : nullptr;
		if (ShadersCompiled(Resource)) { return true; }
#if WITH_EDITOR
		if (Resource) { Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal); }
#endif
		return false;
	}
}

bool UVoxelHorizonSubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
	return Type == EWorldType::Game || Type == EWorldType::PIE;
}

TStatId UVoxelHorizonSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelHorizonSubsystem, STATGROUP_Tickables);
}

void UVoxelHorizonSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	bActive = true;
	World.GetSubsystem<UVoxelTerrainSubsystem>()->OnCoreReady.AddUObject(this, &UVoxelHorizonSubsystem::Start);
	UVoxelConnectionSubsystem* Net = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Net->AreTablesReady()) { Start(); return; }
	TablesHandle = Net->OnTablesReady.AddUObject(this, &UVoxelHorizonSubsystem::Start);
}

bool UVoxelHorizonSubsystem::CanStart() const
{
	return bActive && StartTime <= 0 && GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetCore().IsValid();
}

void UVoxelHorizonSubsystem::Start()
{
	if (!CanStart()) { return; }
	UDbConnection* Net = Connection(GetWorld());
	const FString Type = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldType();
	if (Type.IsEmpty()) { return; }
	const TArray<FWorldType> Worlds = Net->Db->World->Iter();
	const FWorldType* World = Worlds.FindByPredicate([&Type](const auto& Row) { return Row.WorldType == Type; });
	if (!World) { UE_LOG(LogVoxelTerrain, Error, TEXT("Horizon: home world is unavailable.")); return; }
	WorldId = World->Id;
	if (!CreateMaterials()) { bActive = false; return; }
	Net->Db->Section->OnInsert.AddDynamic(this, &UVoxelHorizonSubsystem::Inserted);
	Net->Db->Section->OnUpdate.AddDynamic(this, &UVoxelHorizonSubsystem::Updated);
	Net->Db->Section->OnDelete.AddDynamic(this, &UVoxelHorizonSubsystem::Deleted);
	for (const FSectionType& Row : Net->Db->Section->Iter()) { Remember(Row); }
	Net->Db->World->OnUpdate.AddDynamic(this, &UVoxelHorizonSubsystem::WorldUpdated);
	BuildGenerator(World->Seed);
}

void UVoxelHorizonSubsystem::BuildGenerator(uint64 Seed)
{
	UDbConnection* Net = Connection(GetWorld());
	TArray<FDefinitionFileType> Files = Net->Db->DefinitionFile->Iter();
	TArray<FBlockPaletteType> Palette = Net->Db->BlockPalette->Iter();
	auto Surface = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetCore();
	TWeakObjectPtr<UVoxelHorizonSubsystem> Weak(this);
	WorldSeed = Seed;
	StartTime = FPlatformTime::Seconds();
	UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon: preparing the far terrain generator for world %u, seed %llu"), WorldId, Seed);
	Async(EAsyncExecution::ThreadPool, [Weak, Files = MoveTemp(Files), Palette = MoveTemp(Palette), Surface, Seed]()
	{
		FString Error;
		auto Built = FVoxelHorizonCore::Create(*Surface, Seed, Error);
		auto Disk = MakeShared<FVoxelHorizonCache, ESPMode::ThreadSafe>(Files, Palette, Seed);
		Disk->Trim();
		AsyncTask(ENamedThreads::GameThread, [Weak, Built = MoveTemp(Built), Disk, Error, Seed]()
		{
			if (!Weak.IsValid() || !Weak->bActive) { return; }
			Weak->Cache = Disk;
			Weak->FinishStart(Built, Error, Seed);
		});
	});
}

void UVoxelHorizonSubsystem::FinishStart(TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Built, const FString& Error, uint64 Seed)
{
	if (Seed != WorldSeed) { return; }
	if (!Built) { UE_LOG(LogVoxelTerrain, Error, TEXT("Horizon: %s"), *Error); bActive = false; return; }
	Core = MoveTemp(Built);
	if (!Actor)
	{
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags = RF_Transient;
		Actor = GetWorld()->SpawnActor<AVoxelHorizonActor>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
		Actor->GetTerrain().SetMaterial(0, SolidMaterial);
		Actor->GetTerrain().SetMaterial(1, WaterMaterial);
	}
	Tiles = MakeShared<FVoxelHorizonTiles>(Core.ToSharedRef(), Cache.ToSharedRef(), Actor->GetTerrain());
	for (const FVoxelHorizonEditedSectionRef& Section : PendingEdits) { Tiles->GetEdits().Set(Section); }
	PendingEdits.Reset();
	NextSelection = 0;
	NextRefine = 0;
	LastCamera = FVector(MAX_dbl);
	CurrentReach = -1;
	UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon: generator ready in %.2f seconds; range %.0f m"), FPlatformTime::Seconds() - StartTime, RequestedRange());
}

bool UVoxelHorizonSubsystem::CreateMaterials()
{
	UMaterialInterface* Solid = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Horizon/M_VoxelHorizon.M_VoxelHorizon"));
	UMaterialInterface* Water = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Horizon/M_VoxelHorizonWater.M_VoxelHorizonWater"));
	Parameters = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Horizon/MPC_Horizon.MPC_Horizon"));
	if (!Solid || !Water || !Parameters)
	{
		UE_LOG(LogVoxelTerrain, Error, TEXT("Horizon materials missing. Run Tools/assets/setup_horizon_assets.py with the editor closed."));
		return false;
	}
	Coverage = UTexture2D::CreateTransient(FVoxelHorizonHandOff::MaskSide, FVoxelHorizonHandOff::MaskSide, PF_G8, TEXT("HorizonDetailedCoverage"));
	Coverage->SRGB = false;
	Coverage->Filter = TF_Nearest;
	Coverage->AddressX = TA_Clamp;
	Coverage->AddressY = TA_Clamp;
	auto& Mip = Coverage->GetPlatformData()->Mips[0];
	void* Pixels = Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memzero(Pixels, FVoxelHorizonHandOff::MaskSide * FVoxelHorizonHandOff::MaskSide);
	Mip.BulkData.Unlock();
	Coverage->UpdateResource();
	NearHandOff = MakeShared<FVoxelHorizonHandOff>(*GetWorld(), *Parameters, *Coverage, 0.05);
	GetWorld()->GetParameterCollectionInstance(Parameters)->SetScalarParameterValue(TEXT("HorizonEnabled"), 0.f);
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->BindHorizonCoverage(Coverage);
	SolidMaterial = CreateTerrainMaterial(Solid);
	WaterMaterial = CreateTerrainMaterial(Water);
	return true;
}

UMaterialInstanceDynamic* UVoxelHorizonSubsystem::CreateTerrainMaterial(UMaterialInterface* Material)
{
	auto* Instance = UMaterialInstanceDynamic::Create(Material, this);
	Instance->SetTextureParameterValue(TEXT("DetailedCoverage"), Coverage);
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->BindTileAtlas(*Instance);
	return Instance;
}

bool UVoxelHorizonSubsystem::MaterialsReady() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonSubsystem_MaterialsReady);
	const EShaderPlatform Platform = GetFeatureLevelShaderPlatform_Checked(GetWorld()->GetFeatureLevel());
	for (UMaterialInterface* Material : {SolidMaterial.Get(), WaterMaterial.Get()})
	{
		if (!MaterialReady(Material, Platform)) { return false; }
	}
	return true;
}

void UVoxelHorizonSubsystem::Tick(float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonSubsystem_Tick);
	if (!Tiles) { return; }
	if (!Enabled.GetValueOnGameThread())
	{
		if (!bStopped) { Stop(); }
		return;
	}
	bStopped = false;
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager) { return; }
	FVector Camera;
	FRotator Rotation;
	Player->GetPlayerViewPoint(Camera, Rotation);
	const double Now = FPlatformTime::Seconds();
	SelectWhenDue(Camera, Rotation, Now);
	const bool bReady = MaterialsReady();
	Tiles->Tick(bReady);
	NearHandOff->FollowDrawn(*Tiles, LastCamera, Now, [this] { return DetailRadius(); });
	GetWorld()->GetParameterCollectionInstance(Parameters)->SetScalarParameterValue(TEXT("HorizonEnabled"), static_cast<float>(bReady));
	AnnounceReady();
	ShowStatsOnScreen();
}

void UVoxelHorizonSubsystem::SelectWhenDue(const FVector& Camera, const FRotator& Rotation, double Now)
{
	const bool bMoved = FVector::Distance(Camera, LastCamera) > ReselectBlocks * 100.0;
	const bool bChanged = bMoved || SettingsChanged();
	if (Now >= NextSelection && (bChanged || (Tiles->WantsSelection() && Now >= NextRefine)))
	{
		Select(Camera, Rotation);
		NextSelection = Now + ReselectSeconds;
		NextRefine = Now + RefineSeconds;
	}
}

void UVoxelHorizonSubsystem::AnnounceReady()
{
	if (!bAnnouncedReady && Tiles->IsReady())
	{
		bAnnouncedReady = true;
		UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon coverage ready after %.2f seconds: %s"), FPlatformTime::Seconds() - StartTime, *Tiles->Stats());
	}
	if (bAnnouncedReady && !bAnnouncedComplete && Tiles->IsComplete())
	{
		bAnnouncedComplete = true;
		UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon detail complete after %.2f seconds with %d workers: %s"), FPlatformTime::Seconds() - StartTime,
			WorkerCount(), *Tiles->Stats());
	}
}

void UVoxelHorizonSubsystem::ShowStatsOnScreen() const
{
	if (!ShowStats.GetValueOnGameThread() || !GEngine) { return; }
	GEngine->AddOnScreenDebugMessage(static_cast<uint64>(reinterpret_cast<UPTRINT>(this)), 0.f, FColor::White,
		FString::Printf(TEXT("Horizon: %s, %d workers, reach %.0f m"), *Tiles->Stats(), WorkerCount(), CurrentReach));
}

int32 UVoxelHorizonSubsystem::WorkerCount() const
{
	const int32 Requested = Workers.GetValueOnGameThread();
	if (Requested > 0) { return FMath::Min(Requested, 32); }
	const auto* Near = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	const bool BusyNear = Near && (Near->IsTravellingFast() || Near->MapKnownBlockColumns() < 90000);
	return FMath::Max(1, FPlatformMisc::NumberOfCoresIncludingHyperthreads() / (BusyNear ? 4 : 2));
}

void UVoxelHorizonSubsystem::Stop()
{
	bStopped = true;
	GetWorld()->GetSubsystem<UVoxelSkySubsystem>()->SetPlanet(0, 0);
	Tiles->Tick(false);
	NearHandOff->ReleaseDetailView();
	LastCamera = FVector(MAX_dbl);
	CurrentReach = -1;
}

void UVoxelHorizonSubsystem::Select(const FVector& Camera, const FRotator& Rotation)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonSubsystem_Select);
	LastCamera = Camera;
	LastDetail = DetailDistance();
	LastRange = RequestedRange();
	LastPixelError = PixelErrorShown();
	const FVoxelHorizonSelection Selection = MakeSelection(Camera, Rotation);
	CurrentReach = Core->Reach(Selection.View);
	const double Radius = DetailRadius();
	const float Pull = FMath::Clamp(SeamPull.GetValueOnGameThread(), 0.f, 0.03f);
	const TSet<FIntPoint> Columns = NearHandOff->CoveredColumns(Camera, Radius);
	Tiles->Select(Selection, [&](const FVoxelHorizonTileKey& Key) { return FVoxelHorizonHandOff::Covers(Columns, Key, Camera, Radius); });
	NearHandOff->UpdateSeam(Radius, CurrentReach, Pull);
	NearHandOff->RefreshCoverageMask(Camera, Radius, *Tiles);
	NearHandOff->HandOff(*Tiles, Camera, Radius);
	if (UVoxelHorizonComponent* Terrain = Actor ? &Actor->GetTerrain() : nullptr)
	{
		Terrain->SetPlanet(FMath::Max(PlanetRadius.GetValueOnGameThread(), 0.f), LastDetail / 100.0, Pull);
	}
	GetWorld()->GetSubsystem<UVoxelSkySubsystem>()->SetPlanet(FMath::Max(PlanetRadius.GetValueOnGameThread(), 0.f), Core->SeaLevel() * 100.0);
}

FVoxelHorizonSelection UVoxelHorizonSubsystem::MakeSelection(const FVector& Camera, const FRotator& Rotation) const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	FVector2D Viewport(1920, 1080);
	if (GEngine && GEngine->GameViewport) { GEngine->GameViewport->GetViewportSize(Viewport); }
	const double HalfFov = FMath::DegreesToRadians(FMath::Clamp(Player->PlayerCameraManager->GetFOVAngle(), 5.f, 170.f) * 0.5);
	FVoxelHorizonSelection Selection;
	Selection.View.Camera = ToBlocks(Camera);
	Selection.View.Range = RequestedRange();
	Selection.View.Scale = DetailScreenWidth * 0.5 / FMath::Tan(HalfFov);
	Selection.View.PixelError = PixelErrorShown();
	Selection.View.PlanetRadius = FMath::Max(PlanetRadius.GetValueOnGameThread(), 0.f);
	// The planet stays flat out to the Detail distance even under rock, where near terrain keeps everything.
	Selection.View.Flat = DetailDistance() / 100.0;
	Selection.Forward = ToBlocks(Rotation.Vector()).GetSafeNormal();
	// The widest angle off the view axis, toward a corner of the screen.
	const double HalfDiagonal = FMath::Atan(FMath::Tan(HalfFov) * FVector2D(1.0, Viewport.Y / FMath::Max(Viewport.X, 1.0)).Size());
	Selection.SeesWithin = FMath::Cos(FMath::Min(HalfDiagonal + 0.1, UE_PI));
	Selection.Workers = WorkerCount();
	Selection.SlotBudget = int64(FMath::Clamp(CacheMiB.GetValueOnGameThread(), 32, 384)) * 1024 * 1024 /
		(sizeof(FVoxelHorizonQuad) + sizeof(FVoxelHorizonSurface));
	Selection.Samples = static_cast<uint32>(FMath::Clamp(Samples.GetValueOnGameThread(), 1, 4));
	Selection.SurfaceSamples = static_cast<uint32>(FMath::Clamp(SurfaceSamples.GetValueOnGameThread(), 1, 4));
	return Selection;
}

double UVoxelHorizonSubsystem::DetailRadius() const
{
	// Under rock, near terrain keeps every chunk it received instead of handing caves to far terrain.
	if (GetWorld()->GetSubsystem<UVoxelSkySubsystem>()->IsUnderRock()) { return 1.0e18; }
	return DetailDistance();
}

bool UVoxelHorizonSubsystem::SettingsChanged() const
{
	// A changed setting (Detail distance, Far terrain reach and detail) applies at once, as the settings screen promises.
	return DetailDistance() != LastDetail || RequestedRange() != LastRange || PixelErrorShown() != LastPixelError;
}

double UVoxelHorizonSubsystem::PixelErrorShown() const
{
	return FMath::Clamp(PixelError.GetValueOnGameThread(), 1.f, 32.f);
}

double UVoxelHorizonSubsystem::DetailDistance() const
{
	return FMath::Clamp(DetailRange.GetValueOnGameThread(), 60.f, 750.f) * 100.0;
}

double UVoxelHorizonSubsystem::RequestedRange() const
{
	const double Requested = Range.GetValueOnGameThread();
	if (!Core || !FMath::IsFinite(Requested) || Requested <= 0) { return 0; }
	return FMath::Min(FMath::Max(Requested, 1000.0), Core->HalfSize() * 3.0);
}

double UVoxelHorizonSubsystem::GetFogRange() const
{
	if (!Core || !Enabled.GetValueOnGameThread()) { return 0; }
	return CurrentReach >= 0 ? CurrentReach : RequestedRange();
}

TArray<FIntRect> UVoxelHorizonSubsystem::TakeDrawnChanges()
{
	return Tiles ? Tiles->TakeDrawnChanges() : TArray<FIntRect>();
}

void UVoxelHorizonSubsystem::ReadDrawnTops(const FIntRect& Blocks, TFunctionRef<void(const FVoxelHorizonTileKey&, TConstArrayView<uint16>)> Visit) const
{
	if (Tiles) { Tiles->ReadDrawnTops(Blocks, Visit); }
}

FVector2D UVoxelHorizonSubsystem::GetPlanet() const
{
	if (!Tiles || !Enabled.GetValueOnGameThread()) { return FVector2D::ZeroVector; }
	return FVector2D(FMath::Max(PlanetRadius.GetValueOnGameThread(), 0.f), DetailDistance() / 100.0);
}

bool UVoxelHorizonSubsystem::IsReady() const
{
	return Tiles && Tiles->IsReady();
}

void UVoxelHorizonSubsystem::LogWorkStats() const
{
	if (Tiles) { UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon: %s"), *Tiles->Stats()); }
}

bool UVoxelHorizonSubsystem::IsEditedSection(const FSectionType& Row) const
{
	return Row.Edited && Row.WorldId == WorldId && Row.Blocks.Num() == SectionVolume;
}

void UVoxelHorizonSubsystem::Inserted(const FEventContext& Context, const FSectionType& Row)
{
	Remember(Row);
}

void UVoxelHorizonSubsystem::Remember(const FSectionType& Row)
{
	if (!IsEditedSection(Row)) { return; }
	auto Section = MakeShared<FVoxelHorizonEditedSection, ESPMode::ThreadSafe>();
	Section->Chunk = FIntPoint(Row.ChunkX, Row.ChunkZ);
	Section->Level = Row.Level;
	Section->Blocks = Row.Blocks;
	StoreEditProfile(*Section, Row);
	if (!Tiles) { PendingEdits.Add(Section); return; }
	Tiles->GetEdits().Set(Section);
	Tiles->Invalidate(Section->Chunk);
}

void UVoxelHorizonSubsystem::Updated(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& Row)
{
	Remember(Row);
}

void UVoxelHorizonSubsystem::Deleted(const FEventContext& Context, const FSectionType& Row)
{
	if (!IsEditedSection(Row)) { return; }
	const FIntPoint Chunk(Row.ChunkX, Row.ChunkZ);
	PendingEdits.RemoveAll([&](const FVoxelHorizonEditedSectionRef& Section) { return Section->Chunk == Chunk && Section->Level == Row.Level; });
	if (!Tiles) { return; }
	Tiles->GetEdits().Remove(Chunk, Row.Level);
	Tiles->Invalidate(Chunk);
}

void UVoxelHorizonSubsystem::WorldUpdated(const FEventContext& Context, const FWorldType& OldRow, const FWorldType& NewRow)
{
	if (NewRow.Id != WorldId || NewRow.Seed == WorldSeed) { return; }
	// A new map: its edits arrive again as rows, so only the tiles and generator of the old seed go.
	Tiles.Reset();
	Core.Reset();
	Cache.Reset();
	if (Actor)
	{
		Actor->Destroy();
		Actor = nullptr;
	}
	bAnnouncedReady = false;
	bAnnouncedComplete = false;
	NearHandOff->ReleaseDetailView();
	BuildGenerator(NewRow.Seed);
}

void UVoxelHorizonSubsystem::Deinitialize()
{
	bActive = false;
	Unbind();
	if (Tiles) { LogWorkStats(); }
	Tiles.Reset();
	NearHandOff.Reset();
	Core.Reset();
	Cache.Reset();
	Super::Deinitialize();
}

void UVoxelHorizonSubsystem::Unbind()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	if (UVoxelTerrainSubsystem* Terrain = World->GetSubsystem<UVoxelTerrainSubsystem>()) { Terrain->OnCoreReady.RemoveAll(this); }
	const UGameInstance* Instance = World->GetGameInstance();
	UVoxelConnectionSubsystem* Net = Instance ? Instance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
	if (!Net) { return; }
	Net->OnTablesReady.Remove(TablesHandle);
	if (UDbConnection* Db = Net->GetConnection())
	{
		Db->Db->Section->OnInsert.RemoveAll(this);
		Db->Db->Section->OnUpdate.RemoveAll(this);
		Db->Db->Section->OnDelete.RemoveAll(this);
		Db->Db->World->OnUpdate.RemoveAll(this);
	}
}
