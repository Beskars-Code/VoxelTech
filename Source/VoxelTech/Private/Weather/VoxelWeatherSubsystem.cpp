#include "Weather/VoxelWeatherSubsystem.h"

#include "Async/Async.h"
#include "Camera/PlayerCameraManager.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "ModuleBindings/Tables/DefinitionFileTable.g.h"
#include "ModuleBindings/Tables/ForcedWeatherTable.g.h"
#include "ModuleBindings/Tables/WeatherOffsetTable.g.h"
#include "ModuleBindings/Tables/WorldTable.g.h"
#include "Sky/VoxelSkyCore.h"
#include "Sky/VoxelSkySubsystem.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "Maps/VoxelWeatherMap.h"
#include "Weather/Effects/VoxelWeatherEffects.h"
#include "Weather/VoxelWeatherActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelWeather, Log, All);

namespace
{
	TAutoConsoleVariable<float> FadeSeconds(TEXT("voxel.Weather.Fade"), 6.f,
		TEXT("Seconds the weather at the camera takes to ease most of the way to a change."));

	/** After a pause, effects older than this many seconds are skipped instead of all played at once. */
	constexpr double LongestCatchUp = 1.0;
	/** Centimeters per second. */
	constexpr float SoundSpeed = 34300.f;
	/** How fast the sway phase runs in still air, and how much faster per km/h of wind. */
	constexpr float CalmSway = 1.2f;
	constexpr float SwayPerKmh = 0.035f;
	/** The sway phase wraps here, where every wave the plant material uses repeats, so it never jumps. */
	constexpr float SwayPeriod = UE_TWO_PI * 100.f;
	/** How far in front of the camera a test strike lands, in centimeters, unless given in meters. */
	constexpr double TestStrikeDistance = 30000.0;

	UDbConnection* Connection(const UWorld* World)
	{
		return World->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	}

	double ToBlocks(double Centimeters) { return Centimeters / FVoxelTerrainCore::BlockSize; }

	void StrikeInFront(const TArray<FString>& Args, UWorld* World)
	{
		if (!World) { return; }
		UVoxelWeatherSubsystem* Weather = World->GetSubsystem<UVoxelWeatherSubsystem>();
		APlayerController* Player = World->GetFirstPlayerController();
		if (!Weather || !Player || !Player->PlayerCameraManager) { return; }
		const double Distance = Args.IsEmpty() ? TestStrikeDistance : FCString::Atod(*Args[0]) * 100.0;
		const FVector Ahead = Player->PlayerCameraManager->GetCameraRotation().Vector().GetSafeNormal2D() * Distance;
		// The lightning effect sets the strike on the loaded ground; this height is for land not loaded.
		Weather->StrikeLightning(Player->PlayerCameraManager->GetCameraLocation() + Ahead - FVector(0.0, 0.0, 2000.0));
	}

	FAutoConsoleCommandWithWorldAndArgs StrikeCommand(TEXT("voxel.Weather.Strike"), TEXT("Strikes lightning in front of the camera: 300 m away, or the given meters."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StrikeInFront));
}

bool UVoxelWeatherSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVoxelWeatherSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelWeatherSubsystem, STATGROUP_Tickables);
}

void UVoxelWeatherSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// The world type is known once the terrain starts; the tables once the connection subscribed. Start after both.
	InWorld.GetSubsystem<UVoxelTerrainSubsystem>()->OnCoreReady.AddUObject(this, &UVoxelWeatherSubsystem::Start);
	UVoxelConnectionSubsystem* Net = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Net->AreTablesReady()) { Start(); return; }
	TablesHandle = Net->OnTablesReady.AddUObject(this, &UVoxelWeatherSubsystem::Start);
}

void UVoxelWeatherSubsystem::Deinitialize()
{
	UWorld* World = GetWorld();
	UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	UVoxelConnectionSubsystem* Net = Game ? Game->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
	if (Net)
	{
		Net->OnTablesReady.Remove(TablesHandle);
		if (UDbConnection* Db = Net->GetConnection())
		{
			Db->Db->World->OnUpdate.RemoveAll(this);
			Db->Db->ForcedWeather->OnInsert.RemoveAll(this);
			Db->Db->ForcedWeather->OnUpdate.RemoveAll(this);
			Db->Db->ForcedWeather->OnDelete.RemoveAll(this);
			Db->Db->WeatherOffset->OnInsert.RemoveAll(this);
			Db->Db->WeatherOffset->OnUpdate.RemoveAll(this);
			Db->Db->WeatherOffset->OnDelete.RemoveAll(this);
		}
	}
	bEnded = true;
	Map.Reset();
	Core.Reset();
	Super::Deinitialize();
}

void UVoxelWeatherSubsystem::Start()
{
	if (bStarting || Core) { return; }
	UVoxelConnectionSubsystem* Net = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	const FString Type = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldType();
	if (!Net->AreTablesReady() || Type.IsEmpty()) { return; }
	UDbConnection* Db = Net->GetConnection();
	const TArray<FWorldType> Worlds = Db->Db->World->Iter();
	const FWorldType* World = Worlds.FindByPredicate([&Type](const FWorldType& Row) { return Row.WorldType == Type; });
	if (!World)
	{
		UE_LOG(LogVoxelWeather, Error, TEXT("Weather: the server has no %s world."), *Type);
		return;
	}
	WorldId = World->Id;
	bStarting = true;
	Db->Db->World->OnUpdate.AddDynamic(this, &UVoxelWeatherSubsystem::HandleWorldUpdate);
	Build(*World);
}

void UVoxelWeatherSubsystem::Build(const FWorldType& World)
{
	WorldSeed = World.Seed;
	UDbConnection* Db = Connection(GetWorld());
	TWeakObjectPtr<UVoxelWeatherSubsystem> Weak(this);
	Async(EAsyncExecution::ThreadPool, [Weak, Files = Db->Db->DefinitionFile->Iter(), Palette = Db->Db->BlockPalette->Iter(), Type = World.WorldType, Seed = World.Seed]()
	{
		FString Error;
		auto Built = FVoxelWeatherCore::Create(Files, Palette, Type, Seed, Error);
		AsyncTask(ENamedThreads::GameThread, [Weak, Built = MoveTemp(Built), Error, Seed]()
		{
			if (Weak.IsValid()) { Weak->FinishStart(Built, Error, Seed); }
		});
	});
}

void UVoxelWeatherSubsystem::FinishStart(TSharedPtr<FVoxelWeatherCore, ESPMode::ThreadSafe> Built, const FString& Error, uint64 Seed)
{
	if (bEnded || Seed != WorldSeed) { return; }
	if (!Built)
	{
		if (Error.IsEmpty()) { UE_LOG(LogVoxelWeather, Log, TEXT("Weather: this world has no weather.")); }
		else { UE_LOG(LogVoxelWeather, Error, TEXT("Weather: %s"), *Error); }
		return;
	}
	const bool bFirst = !Core;
	Core = MoveTemp(Built);
	CameraPlaceBlock.Reset();
	MakeMap();
	if (!bFirst)
	{
		UE_LOG(LogVoxelWeather, Log, TEXT("Weather follows the new seed %llu of world %u"), Seed, WorldId);
		return;
	}
	ReadOverrides();
	ListenToRows();
	FActorSpawnParameters Parameters;
	Parameters.Name = TEXT("VoxelWeather");
	Actor = GetWorld()->SpawnActor<AVoxelWeatherActor>(Parameters);
	Actor->Setup(*Core);
	// One handler per effect kind, under the kind's name in definitions/weather_effects. A new kind registers here.
	EffectKinds.Add(TEXT("lightning"), MakeUnique<FVoxelLightningEffect>());
	EffectKinds.Add(TEXT("roll"), MakeUnique<FVoxelRollEffect>());
	PlayedUntil = FVoxelSkyCore::UtcNow();
	UE_LOG(LogVoxelWeather, Log, TEXT("Weather ready: %d weather types (%s), %d precipitation kinds, %d effects"),
		Core->TypeIds().Num(), *FString::Join(Core->TypeNames(), TEXT(", ")), Core->Precipitations().Num(), Core->Effects().Num());
}

void UVoxelWeatherSubsystem::MakeMap()
{
	Collection = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Weather/MPC_Weather.MPC_Weather"));
	UTextureRenderTarget2D* MapTarget = LoadObject<UTextureRenderTarget2D>(nullptr, TEXT("/Game/Weather/RT_WeatherMap.RT_WeatherMap"));
	if (!Collection || !MapTarget)
	{
		UE_LOG(LogVoxelWeather, Error, TEXT("Weather: /Game/Weather assets are missing; run Tools/assets/setup_weather_assets.py with the editor closed. Plants keep a light breeze."));
	}
	if (MapTarget) { Map = MakeShared<FVoxelWeatherMap>(Core.ToSharedRef(), MapTarget); }
}

void UVoxelWeatherSubsystem::ListenToRows()
{
	UDbConnection* Db = Connection(GetWorld());
	Db->Db->ForcedWeather->OnInsert.AddDynamic(this, &UVoxelWeatherSubsystem::HandleForcedInsert);
	Db->Db->ForcedWeather->OnUpdate.AddDynamic(this, &UVoxelWeatherSubsystem::HandleForcedUpdate);
	Db->Db->ForcedWeather->OnDelete.AddDynamic(this, &UVoxelWeatherSubsystem::HandleForcedDelete);
	Db->Db->WeatherOffset->OnInsert.AddDynamic(this, &UVoxelWeatherSubsystem::HandleOffsetInsert);
	Db->Db->WeatherOffset->OnUpdate.AddDynamic(this, &UVoxelWeatherSubsystem::HandleOffsetUpdate);
	Db->Db->WeatherOffset->OnDelete.AddDynamic(this, &UVoxelWeatherSubsystem::HandleOffsetDelete);
}

void UVoxelWeatherSubsystem::ReadOverrides()
{
	UDbConnection* Db = Connection(GetWorld());
	Overrides = FVoxelWeatherOverrides();
	ReadForced(*Db);
	ReadOffsets(*Db);
	const double Left = Overrides.ForcedUntil - FVoxelSkyCore::UtcNow();
	const FString Forced = Overrides.Forced != INDEX_NONE && Left > 0.0
		? FString::Printf(TEXT("%s forced for %.0f more seconds"), *Core->TypeNames()[Overrides.Forced], Left)
		: FString(TEXT("natural weather"));
	UE_LOG(LogVoxelWeather, Log, TEXT("Weather rows: %s, wind %+.0f km/h, precipitation %+.0f"), *Forced, Overrides.Wind, Overrides.Precipitation);
}

void UVoxelWeatherSubsystem::ReadForced(UDbConnection& Db)
{
	// Unique on the world: an absent row comes back empty, naming no weather type.
	const FForcedWeatherType Row = Db.Db->ForcedWeather->WorldId->Find(WorldId);
	Overrides.Forced = Core->TypeIds().IndexOfByKey(Row.Weather);
	Overrides.ForcedUntil = Row.Until.GetMicroseconds() / 1.0e6;
}

void UVoxelWeatherSubsystem::ReadOffsets(UDbConnection& Db)
{
	const FWeatherOffsetType Row = Db.Db->WeatherOffset->WorldId->Find(WorldId);
	Overrides.Wind = Row.Wind;
	Overrides.Precipitation = Row.Precipitation;
}

void UVoxelWeatherSubsystem::Tick(float DeltaTime)
{
	FVector Camera;
	if (!Core || !Actor || !CameraLocation(Camera)) { return; }
	UpdateLocal(Camera, DeltaTime);
	if (Map) { Map->Update(Camera, Overrides); }
	UpdateCollection(DeltaTime);
	Actor->Show(*Local, Camera, FlashLevel, Map ? Map->GetMostWet() : 0.f);
	FVoxelSkyWeather SkyWeather;
	SkyWeather.Darkness = Local->Darkness;
	SkyWeather.Flash = FlashLevel;
	SkyWeather.Clouds = Local->Clouds;
	SkyWeather.Seed = static_cast<uint32>(WorldSeed ^ (WorldSeed >> 32));
	SkyWeather.Temperature = CameraPlace.Temperature;
	SkyWeather.Haze = Actor->GetHaze();
	GetWorld()->GetSubsystem<UVoxelSkySubsystem>()->SetWeather(SkyWeather);
	// Lightning sets it again every frame it shines.
	FlashLevel = 0.f;
	PlayEvents(Camera);
}

bool UVoxelWeatherSubsystem::CameraLocation(FVector& Out) const
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager) { return false; }
	Out = Player->PlayerCameraManager->GetCameraLocation();
	return true;
}

void UVoxelWeatherSubsystem::UpdateLocal(const FVector& Camera, float DeltaTime)
{
	const double X = ToBlocks(Camera.X), Z = ToBlocks(Camera.Y);
	const FIntPoint Block(FMath::FloorToInt32(X), FMath::FloorToInt32(Z));
	if (CameraPlaceBlock != Block)
	{
		CameraPlace = Core->Place(Block.X + 0.5, Block.Y + 0.5);
		CameraPlaceBlock = Block;
	}
	const FVoxelWeatherSample Target = Core->Sample(CameraPlace, X, Z, FVoxelSkyCore::UtcNow(), Overrides);
	const int32 Before = Local ? Local->Weather : INDEX_NONE;
	if (!Local) { Local = Target; }
	else { Local->BlendToward(Target, 1.f - FMath::Exp(-DeltaTime / FMath::Max(FadeSeconds.GetValueOnGameThread(), 0.01f))); }
	if (Local->Weather != Before)
	{
		UE_LOG(LogVoxelWeather, Log, TEXT("Weather at the camera: %s, wind %.0f km/h, precipitation value %.0f (block %d, %d)"),
			*Core->TypeNames()[Local->Weather], Target.Wind.Size(), Target.PrecipitationValue, Block.X, Block.Y);
	}
}

void UVoxelWeatherSubsystem::UpdateCollection(float DeltaTime)
{
	const float Speed = Local->Wind.Size();
	WindPhase = FMath::Fmod(WindPhase + DeltaTime * (CalmSway + SwayPerKmh * Speed), SwayPeriod);
	UMaterialParameterCollectionInstance* Values = Collection ? GetWorld()->GetParameterCollectionInstance(Collection) : nullptr;
	if (!Values) { return; }
	const FVector2f Direction = Speed > 0.01f ? Local->Wind / Speed : FVector2f(1.f, 0.f);
	Values->SetVectorParameterValue(TEXT("WindDirection"), FLinearColor(Direction.X, Direction.Y, 0.f, 0.f));
	Values->SetScalarParameterValue(TEXT("WindPhase"), WindPhase);
	Values->SetScalarParameterValue(TEXT("Gusts"), Local->Gusts);
	if (Map)
	{
		const FVector3f Area = Map->Area();
		Values->SetVectorParameterValue(TEXT("MapArea"), FLinearColor(Area.X, Area.Y, Area.Z, 0.f));
	}
}

void UVoxelWeatherSubsystem::PlayEvents(const FVector& Camera)
{
	const double Now = FVoxelSkyCore::UtcNow();
	const double From = FMath::Max(PlayedUntil, Now - LongestCatchUp);
	PlayedUntil = Now;
	if (Now <= From) { return; }
	for (const FVoxelWeatherEvent& Event : Core->Events(ToBlocks(Camera.X), ToBlocks(Camera.Y), From, Now, Overrides))
	{
		PlayEvent(Core->Effects()[Event.Effect], Event);
	}
}

void UVoxelWeatherSubsystem::PlayEvent(const FVoxelWeatherEffectInfo& Effect, const FVoxelWeatherEvent& Event)
{
	if (const TUniquePtr<IVoxelWeatherEffect>* Handler = EffectKinds.Find(Effect.Kind))
	{
		(*Handler)->Play(*this, Effect, Event);
		return;
	}
	bool bReported = false;
	UnknownKinds.Add(Effect.Kind, &bReported);
	if (!bReported) { UE_LOG(LogVoxelWeather, Error, TEXT("Weather: no game code draws effect kind '%s' (%s); register a handler in UVoxelWeatherSubsystem."), *Effect.Kind.ToString(), *Effect.Id); }
}

FString UVoxelWeatherSubsystem::GetLocalWeatherType() const
{
	return Core && Local ? Core->TypeIds()[Local->Weather] : FString();
}

FString UVoxelWeatherSubsystem::GetLocalWeatherName() const
{
	return Core && Local ? Core->TypeNames()[Local->Weather] : FString();
}

TOptional<float> UVoxelWeatherSubsystem::GetLocalTemperature() const
{
	return Local ? TOptional<float>(CameraPlace.Temperature) : TOptional<float>();
}

TOptional<float> UVoxelWeatherSubsystem::GetLocalHumidity() const
{
	return Local ? TOptional<float>(CameraPlace.Humidity) : TOptional<float>();
}

TOptional<int32> UVoxelWeatherSubsystem::GetLocalBiome() const
{
	return Local ? TOptional<int32>(CameraPlace.Biome) : TOptional<int32>();
}

TOptional<FVoxelWeatherPlace> UVoxelWeatherSubsystem::GetPlace(int32 X, int32 Z) const
{
	return Core ? TOptional<FVoxelWeatherPlace>(Core->Place(X + 0.5, Z + 0.5)) : TOptional<FVoxelWeatherPlace>();
}

void UVoxelWeatherSubsystem::Flash(float Strength)
{
	FlashLevel = FMath::Max(FlashLevel, FMath::Clamp(Strength, 0.f, 1.f));
}

void UVoxelWeatherSubsystem::StrikeLightning(const FVector& Location)
{
	if (!Core) { return; }
	const FVoxelWeatherEffectInfo* Lightning = Core->Effects().FindByPredicate([](const FVoxelWeatherEffectInfo& Effect) { return Effect.Kind == TEXT("lightning"); });
	FVoxelWeatherEffectInfo Effect;
	Effect.Kind = TEXT("lightning");
	const uint64 Seed = static_cast<uint64>(FMath::Rand()) << 16 ^ FMath::Rand();
	PlayEvent(Lightning ? *Lightning : Effect, FVoxelWeatherEvent{INDEX_NONE, Location, FVoxelSkyCore::UtcNow(), Seed, 1.f});
}

void UVoxelWeatherSubsystem::Thunder(const FVector& Location, float Strength)
{
	FVector Camera;
	if (!Actor || !CameraLocation(Camera)) { return; }
	const float Distance = static_cast<float>(FVector::Dist(Camera, Location));
	Actor->Thunder(Distance / SoundSpeed, Strength, Distance);
}

void UVoxelWeatherSubsystem::HandleWorldUpdate(const FEventContext& Context, const FWorldType& OldRow, const FWorldType& NewRow)
{
	if (NewRow.Id == WorldId && NewRow.Seed != WorldSeed) { Build(NewRow); }
}

void UVoxelWeatherSubsystem::HandleForcedInsert(const FEventContext& Context, const FForcedWeatherType& NewRow) { ReadOverrides(); }
void UVoxelWeatherSubsystem::HandleForcedUpdate(const FEventContext& Context, const FForcedWeatherType& OldRow, const FForcedWeatherType& NewRow) { ReadOverrides(); }
void UVoxelWeatherSubsystem::HandleForcedDelete(const FEventContext& Context, const FForcedWeatherType& DeletedRow) { ReadOverrides(); }
void UVoxelWeatherSubsystem::HandleOffsetInsert(const FEventContext& Context, const FWeatherOffsetType& NewRow) { ReadOverrides(); }
void UVoxelWeatherSubsystem::HandleOffsetUpdate(const FEventContext& Context, const FWeatherOffsetType& OldRow, const FWeatherOffsetType& NewRow) { ReadOverrides(); }
void UVoxelWeatherSubsystem::HandleOffsetDelete(const FEventContext& Context, const FWeatherOffsetType& DeletedRow) { ReadOverrides(); }
