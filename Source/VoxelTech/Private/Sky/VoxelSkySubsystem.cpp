#include "Sky/VoxelSkySubsystem.h"

#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "ModuleBindings/Tables/DefinitionFileTable.g.h"
#include "ModuleBindings/Tables/WorldClockTable.g.h"
#include "Sky/VoxelSkyCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelSky, Log, All);

namespace
{
	TAutoConsoleVariable<float> HeldHour(TEXT("voxel.Sky.Hour"), -1.f,
		TEXT("Holds the sky at this hour (0 to 24) on this machine only, for tests and screenshots; -1 follows the world's clock."));

	/** Where the sky's reach is felt around a covered block (blocks along x and z, at its height): 16 blocks out, past the widest tree crown. */
	const FIntPoint AroundBlock[] = {{16, 0}, {-16, 0}, {0, 16}, {0, -16}, {11, 11}, {11, -11}, {-11, 11}, {-11, -11}};
	/** Seconds for the under-rock value to move halfway to what the camera's place gives now. */
	constexpr float UnderRockHalfLife = 0.5f;
	/** IsUnderRock turns on above the first and off below the second. */
	constexpr float EnterRock = 0.75f;
	constexpr float LeaveRock = 0.25f;

	UDbConnection* Connection(const UWorld* World)
	{
		return World->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	}

	/** How far under rock a block (world blocks) is: 0 when the sky reaches it, else the share of the open blocks around it
	 *  the sky does not reach either. Blocks inside rock (a cliff beside an overhang) do not count; with none left, 1. */
	float UnderRockAt(const UVoxelTerrainSubsystem& Terrain, const FIntVector& Block)
	{
		if (Terrain.IsOpenSky(Block)) { return 0.f; }
		int32 Counted = 0;
		int32 Covered = 0;
		for (const FIntPoint& Step : AroundBlock)
		{
			const FIntVector Near = Block + FIntVector(Step.X, 0, Step.Y);
			if (Terrain.IsOpaqueAt(Near)) { continue; }
			++Counted;
			Covered += Terrain.IsOpenSky(Near) ? 0 : 1;
		}
		return Counted > 0 ? static_cast<float>(Covered) / static_cast<float>(Counted) : 1.f;
	}
}

bool UVoxelSkySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVoxelSkySubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelSkySubsystem, STATGROUP_Tickables);
}

void UVoxelSkySubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// The sky owns the lights and exposure from the start, also in a world without day and night.
	FActorSpawnParameters Parameters;
	Parameters.Name = TEXT("VoxelSky");
	Actor = InWorld.SpawnActor<AVoxelSkyActor>(Parameters);
	Actor->FindLevelSky(InWorld);
	// The world type is known once the terrain starts; the tables once the connection subscribed. Start after both.
	InWorld.GetSubsystem<UVoxelTerrainSubsystem>()->OnCoreReady.AddUObject(this, &UVoxelSkySubsystem::Start);
	UVoxelConnectionSubsystem* Net = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Net->AreTablesReady()) { Start(); return; }
	TablesHandle = Net->OnTablesReady.AddUObject(this, &UVoxelSkySubsystem::Start);
}

void UVoxelSkySubsystem::Deinitialize()
{
	UWorld* World = GetWorld();
	UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	UVoxelConnectionSubsystem* Net = Game ? Game->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
	if (Net)
	{
		Net->OnTablesReady.Remove(TablesHandle);
		if (UDbConnection* Db = Net->GetConnection(); Db && Core)
		{
			Db->Db->WorldClock->OnInsert.RemoveAll(this);
			Db->Db->WorldClock->OnUpdate.RemoveAll(this);
			Db->Db->WorldClock->OnDelete.RemoveAll(this);
		}
	}
	bEnded = true;
	Core.Reset();
	Super::Deinitialize();
}

void UVoxelSkySubsystem::Start()
{
	if (bStarting || Core) { return; }
	UVoxelConnectionSubsystem* Net = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	const FString Type = Terrain->GetWorldType();
	if (!Net->AreTablesReady() || Type.IsEmpty()) { return; }
	WorldId = Terrain->GetWorldId();
	bStarting = true;
	TWeakObjectPtr<UVoxelSkySubsystem> Weak(this);
	Async(EAsyncExecution::ThreadPool, [Weak, Files = Net->GetConnection()->Db->DefinitionFile->Iter(), Type]()
	{
		FString Error;
		auto Built = FVoxelSkyCore::Create(Files, Type, Error);
		AsyncTask(ENamedThreads::GameThread, [Weak, Built = MoveTemp(Built), Error]()
		{
			if (Weak.IsValid()) { Weak->FinishStart(Built, Error); }
		});
	});
}

void UVoxelSkySubsystem::FinishStart(TSharedPtr<FVoxelSkyCore, ESPMode::ThreadSafe> Built, const FString& Error)
{
	if (bEnded) { return; }
	if (!Built)
	{
		if (Error.IsEmpty()) { UE_LOG(LogVoxelSky, Log, TEXT("Sky: this world has no day and night; the sun stays where the level puts it.")); }
		else { UE_LOG(LogVoxelSky, Error, TEXT("Sky: %s"), *Error); }
		return;
	}
	Core = MoveTemp(Built);
	UDbConnection* Db = Connection(GetWorld());
	ReadClock();
	ListenToRows(*Db);
	Actor->BeginDayAndNight(*Core);
}

void UVoxelSkySubsystem::ListenToRows(UDbConnection& Db)
{
	Db.Db->WorldClock->OnInsert.AddDynamic(this, &UVoxelSkySubsystem::HandleClockInsert);
	Db.Db->WorldClock->OnUpdate.AddDynamic(this, &UVoxelSkySubsystem::HandleClockUpdate);
	Db.Db->WorldClock->OnDelete.AddDynamic(this, &UVoxelSkySubsystem::HandleClockDelete);
}

void UVoxelSkySubsystem::ReadClock()
{
	// Unique on the world: an absent row comes back empty, an offset of 0.
	ClockOffset = Connection(GetWorld())->Db->WorldClock->WorldId->Find(WorldId).Offset;
	const FVoxelSkyNow Now = Core->At(FVoxelSkyCore::UtcNow(), ClockOffset, {});
	UE_LOG(LogVoxelSky, Log, TEXT("Sky clock: offset %.0f s, %02d:%02d on day %lld"),
		ClockOffset, FMath::FloorToInt32(Now.Time * 24.0), FMath::FloorToInt32(Now.Time * 1440.0) % 60, Now.Day);
}

void UVoxelSkySubsystem::Tick(float DeltaTime)
{
	FVector Camera;
	if (!Actor || !CameraLocation(Camera)) { return; }
	MeasureUnderRock(Camera, DeltaTime);
	if (!Core)
	{
		Actor->Show(nullptr, Camera, Weather);
		return;
	}
	const FVoxelSkyNow Now = NowHere();
	Actor->Show(&Now, Camera, Weather);
}

FVoxelSkyNow UVoxelSkySubsystem::NowHere() const
{
	const float Hour = HeldHour.GetValueOnGameThread();
	const TOptional<double> Held = Hour >= 0.f ? TOptional<double>(FMath::Fmod(Hour, 24.f) / 24.0) : TOptional<double>();
	return Core->At(FVoxelSkyCore::UtcNow(), ClockOffset, Held);
}

TOptional<int32> UVoxelSkySubsystem::GetClockMinute() const
{
	if (!Core)
	{
		return {};
	}
	return FMath::FloorToInt32(NowHere().Time * 1440.0) % 1440;
}

bool UVoxelSkySubsystem::CameraLocation(FVector& Out) const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager) { return false; }
	Out = Player->PlayerCameraManager->GetCameraLocation();
	return true;
}

void UVoxelSkySubsystem::MeasureUnderRock(const FVector& Camera, float DeltaTime)
{
	// Unreal's X, Y, Z are the world's x, z and height.
	const double Size = FVoxelTerrainCore::BlockSize;
	const FIntVector Eye(FMath::FloorToInt32(Camera.X / Size), FMath::FloorToInt32(Camera.Z / Size), FMath::FloorToInt32(Camera.Y / Size));
	const float Here = UnderRockAt(*GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>(), Eye);
	UnderRock = FMath::Lerp(Here, UnderRock, FMath::Pow(0.5f, DeltaTime / UnderRockHalfLife));
	// Settle on it, so the fog stops changing once the camera's place does.
	if (FMath::IsNearlyEqual(UnderRock, Here, 0.001f)) { UnderRock = Here; }
	bUnderRock = UnderRock > (bUnderRock ? LeaveRock : EnterRock);
}

void UVoxelSkySubsystem::HandleClockInsert(const FEventContext& Context, const FWorldClockType& NewRow) { ReadClock(); }
void UVoxelSkySubsystem::HandleClockUpdate(const FEventContext& Context, const FWorldClockType& OldRow, const FWorldClockType& NewRow) { ReadClock(); }
void UVoxelSkySubsystem::HandleClockDelete(const FEventContext& Context, const FWorldClockType& DeletedRow) { ReadClock(); }
