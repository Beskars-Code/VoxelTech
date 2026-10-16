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

	UDbConnection* Connection(const UWorld* World)
	{
		return World->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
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

FString UVoxelSkySubsystem::GetClockText() const
{
	if (!Core)
	{
		return FString();
	}
	const int32 Minutes = FMath::FloorToInt32(NowHere().Time * 1440.0) % 1440;
	return FString::Printf(TEXT("%02d:%02d"), Minutes / 60, Minutes % 60);
}

bool UVoxelSkySubsystem::CameraLocation(FVector& Out) const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager) { return false; }
	Out = Player->PlayerCameraManager->GetCameraLocation();
	return true;
}

void UVoxelSkySubsystem::HandleClockInsert(const FEventContext& Context, const FWorldClockType& NewRow) { ReadClock(); }
void UVoxelSkySubsystem::HandleClockUpdate(const FEventContext& Context, const FWorldClockType& OldRow, const FWorldClockType& NewRow) { ReadClock(); }
void UVoxelSkySubsystem::HandleClockDelete(const FEventContext& Context, const FWorldClockType& DeletedRow) { ReadClock(); }
