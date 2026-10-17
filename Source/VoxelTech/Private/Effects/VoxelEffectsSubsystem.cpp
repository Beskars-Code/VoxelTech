#include "Effects/VoxelEffectsSubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Effects/VoxelEffectsActor.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "ModuleBindings/Tables/DefinitionFileTable.g.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "Weather/VoxelWeatherSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelEffects, Log, All);

namespace
{
	const TCHAR* EffectMaterialPath = TEXT("/Game/Effects/M_VoxelEffect.M_VoxelEffect");
	const TCHAR* SeeThroughMaterialPath = TEXT("/Game/Effects/M_VoxelEffectSeeThrough.M_VoxelEffectSeeThrough");
	/** Block lights flicker within this many centimeters of the camera; farther ones are too far to tell. */
	constexpr double FlickerReach = 4000.0;
	/** The longest step particles take at once, so a hitch never flings them. */
	constexpr float LongestStep = 0.1f;

	TAutoConsoleVariable<int32> CVarDraw(TEXT("voxel.Effects.Draw"), 1,
		TEXT("1 draws effect particles; 0 hides them and stops spawning new ones, to compare a scene or its frame time without them."));

	/**
	 * How bright a flame is now, from 1 - Flicker to 1: a few sines at a phase from its block column, so
	 * neighbors never flicker together. M_VoxelGlowModel (FLICKER_HLSL in Tools/assets/setup_editor_assets.py)
	 * uses the same formula, so a torch's flame and its light dim together.
	 */
	float FlameBrightness(const FVector& Location, double Seconds, float Flicker)
	{
		const uint32 X = static_cast<uint32>(FMath::FloorToInt(Location.X / FVoxelTerrainCore::BlockSize));
		const uint32 Y = static_cast<uint32>(FMath::FloorToInt(Location.Y / FVoxelTerrainCore::BlockSize));
		const float Phase = static_cast<float>(((X * 73856093u) ^ (Y * 19349663u)) & 1023u) / 1024.f * UE_TWO_PI;
		const float Time = static_cast<float>(Seconds);
		const float Wave = 0.5f + 0.25f * FMath::Sin(Time * 9.1f + Phase) + 0.15f * FMath::Sin(Time * 15.7f + Phase * 2.3f)
			+ 0.1f * FMath::Sin(Time * 27.3f + Phase * 4.1f);
		return 1.f - Flicker * Wave;
	}

	/** voxel.Effects.Play <id>: plays an effect once on the ground 8 blocks in front of the camera, in the ground's colors. */
	void PlayInFront(const TArray<FString>& Args, UWorld* World)
	{
		const APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
		if (Args.IsEmpty() || !Player || !Player->PlayerCameraManager) { return; }
		const UVoxelTerrainSubsystem* Terrain = World->GetSubsystem<UVoxelTerrainSubsystem>();
		const FVector Ahead = Player->PlayerCameraManager->GetCameraRotation().Vector().GetSafeNormal2D() * 800.0;
		const FVector Location = Player->PlayerCameraManager->GetCameraLocation() + Ahead;
		const FVector Blocks = FVoxelMotion::FromUnreal(Location);
		const double Ground = Terrain->FloorBelow(Blocks);
		const uint16 GroundBlock = Terrain->BlockAt(FIntVector(FMath::FloorToInt(Blocks.X), FMath::FloorToInt(Ground) - 1, FMath::FloorToInt(Blocks.Z)));
		const FVector OnGround(Location.X, Location.Y, Ground * FVoxelTerrainCore::BlockSize);
		if (!World->GetSubsystem<UVoxelEffectsSubsystem>()->Play(Args[0], OnGround, GroundBlock))
		{
			UE_LOG(LogVoxelEffects, Warning, TEXT("Effects: no effect '%s' that plays once (one that plays on and on only plays from blocks), or the effects have not started."), *Args[0]);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs PlayCommand(TEXT("voxel.Effects.Play"),
		TEXT("Plays an effect once on the ground 8 blocks in front of the camera, in the ground's colors: voxel.Effects.Play voxeltech:block_debris"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PlayInFront));
}

bool UVoxelEffectsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVoxelEffectsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelEffectsSubsystem, STATGROUP_Tickables);
}

void UVoxelEffectsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// The terrain's core is built from the server's definitions and palette: once it is, so are the effects.
	UVoxelTerrainSubsystem* Terrain = InWorld.GetSubsystem<UVoxelTerrainSubsystem>();
	Terrain->OnCoreReady.AddUObject(this, &UVoxelEffectsSubsystem::Start);
	if (Terrain->GetCore()) { Start(); }
}

void UVoxelEffectsSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (UVoxelTerrainSubsystem* Terrain = World->GetSubsystem<UVoxelTerrainSubsystem>())
		{
			Terrain->OnCoreReady.RemoveAll(this);
			Terrain->OnEffectSpotsChanged.RemoveAll(this);
			Terrain->OnBlocksRemoved.RemoveAll(this);
		}
	}
	Core.Reset();
	Super::Deinitialize();
}

void UVoxelEffectsSubsystem::Start()
{
	if (Core) { return; }
	UVoxelConnectionSubsystem* Net = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Net->GetConnection();
	if (!Db || !Net->AreTablesReady()) { return; }
	FString Error;
	Core = FVoxelEffectsCore::Create(Db->Db->DefinitionFile->Iter(), Db->Db->BlockPalette->Iter(), FPlatformTime::Cycles64(), Error);
	if (!Core)
	{
		UE_LOG(LogVoxelEffects, Error, TEXT("Effects: %s"), *Error);
		return;
	}
	if (!SpawnActor())
	{
		Core.Reset();
		return;
	}
	UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	Terrain->OnEffectSpotsChanged.AddUObject(this, &UVoxelEffectsSubsystem::HandleEffectSpots);
	Terrain->OnBlocksRemoved.AddUObject(this, &UVoxelEffectsSubsystem::HandleBlocksRemoved);
	UE_LOG(LogVoxelEffects, Log, TEXT("Effects: started."));
}

bool UVoxelEffectsSubsystem::SpawnActor()
{
	UMaterialInterface* Solid = LoadObject<UMaterialInterface>(nullptr, EffectMaterialPath);
	UMaterialInterface* SeeThrough = LoadObject<UMaterialInterface>(nullptr, SeeThroughMaterialPath);
	if (!Solid || !SeeThrough)
	{
		UE_LOG(LogVoxelEffects, Error, TEXT("Effects: /Game/Effects materials are missing; run Tools/assets/setup_editor_assets.py with the editor closed."));
		return false;
	}
	TArray<FVoxelEffectShape> Shapes = Core->Shapes();
	if (Shapes.IsEmpty())
	{
		UE_LOG(LogVoxelEffects, Log, TEXT("Effects: none to draw: the definitions have no effects."));
		return false;
	}
	if (Shapes.Num() > AVoxelEffectsActor::MostShapes)
	{
		UE_LOG(LogVoxelEffects, Error, TEXT("Effects: none drawn: %d particle shapes, at most %d can be."), Shapes.Num(), AVoxelEffectsActor::MostShapes);
		return false;
	}
	FActorSpawnParameters Parameters;
	Parameters.Name = TEXT("VoxelEffects");
	Actor = GetWorld()->SpawnActor<AVoxelEffectsActor>(Parameters);
	Actor->Setup(Solid, SeeThrough, MoveTemp(Shapes));
	return true;
}

void UVoxelEffectsSubsystem::Tick(float DeltaTime)
{
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Core || !Actor || !Player || !Player->PlayerCameraManager) { return; }
	const FVector Camera = Player->PlayerCameraManager->GetCameraLocation();
	FlickerLights(Camera);
	Actor->SetActorHiddenInGame(CVarDraw.GetValueOnGameThread() == 0);
	if (Actor->IsHidden()) { return; }
	const FVector Origin = Actor->Follow(Camera);
	const FVoxelEffectsFrame Frame{FVoxelMotion::FromUnreal(Camera), Wind(), FMath::Min(DeltaTime, LongestStep), FVoxelMotion::FromUnreal(Origin)};
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	Core->Step(Frame, [Terrain](const FVector& Point) { return Terrain->FloorBelow(Point); }, Actor->Texels(), AVoxelEffectsActor::MostPerShape, Counts);
	Actor->Show(Counts);
	ReportCount();
}

void UVoxelEffectsSubsystem::ReportCount() const
{
	// Every few seconds, for captures with `log LogVoxelEffects Verbose`.
	constexpr double ReportSeconds = 5.0;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastReport < ReportSeconds) { return; }
	LastReport = Now;
	uint32 Count = 0;
	for (const uint32 OfShape : Counts) { Count += OfShape; }
	UE_LOG(LogVoxelEffects, Verbose, TEXT("Effects: %u particles"), Count);
}

bool UVoxelEffectsSubsystem::Play(const FString& Effect, const FVector& Location, uint16 ColorsOf)
{
	if (!Core) { return false; }
	const FVector Blocks = FVoxelMotion::FromUnreal(Location);
	return Core->Play(Effect, FVector(FMath::FloorToDouble(Blocks.X), FMath::FloorToDouble(Blocks.Y), FMath::FloorToDouble(Blocks.Z)), ColorsOf);
}

void UVoxelEffectsSubsystem::HandleEffectSpots(const FIntPoint& Chunk, const TArray<FVoxelEffectSpot>& Spots)
{
	Core->SetColumn(Chunk, Spots);
}

void UVoxelEffectsSubsystem::HandleBlocksRemoved(const TArray<FVoxelRemovedBlock>& Blocks)
{
	for (const FVoxelRemovedBlock& Block : Blocks)
	{
		UE_LOG(LogVoxelEffects, Verbose, TEXT("Effects: block %u at %s broke"), Block.Number, *Block.Block.ToString());
		Core->Trigger(EVoxelEffectTrigger::Break, Block.Block, Block.Number);
	}
}

void UVoxelEffectsSubsystem::FlickerLights(const FVector& Camera) const
{
	const double Seconds = GetWorld()->GetTimeSeconds();
	GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->ForEachFlickeringLight(Camera, FlickerReach,
		[Seconds](UPointLightComponent& Light, float Intensity, float Flicker)
		{
			Light.SetIntensity(Intensity * FlameBrightness(Light.GetComponentLocation(), Seconds, Flicker));
		});
}

FVector2f UVoxelEffectsSubsystem::Wind() const
{
	const UVoxelWeatherSubsystem* Weather = GetWorld()->GetSubsystem<UVoxelWeatherSubsystem>();
	const FVoxelWeatherSample* Local = Weather ? Weather->GetLocal() : nullptr;
	// km/h toward Unreal's X and Y (the world's x and z) to blocks (meters) per second.
	return Local ? Local->Wind / 3.6f : FVector2f::ZeroVector;
}
