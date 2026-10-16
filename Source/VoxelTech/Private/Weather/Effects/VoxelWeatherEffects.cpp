#include "VoxelWeatherEffects.h"

#include "Camera/PlayerCameraManager.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "Sky/VoxelSkyCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "Weather/Effects/VoxelLightningBolt.h"
#include "Weather/Effects/VoxelRollingActor.h"
#include "Weather/VoxelWeatherSubsystem.h"

namespace
{
	/** Most rolling models at once. */
	constexpr int32 MostRolling = 12;

	/** The palette number of a variant, or 0 when the server has none. */
	uint16 PaletteNumber(UWorld& World, const FString& Variant)
	{
		UDbConnection* Connection = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
		return Connection->Db->BlockPalette->Variant->Find(Variant).Number;
	}
}

void FVoxelLightningEffect::Play(UVoxelWeatherSubsystem& Weather, const FVoxelWeatherEffectInfo& Effect, const FVoxelWeatherEvent& Event)
{
	UWorld* World = Weather.GetWorld();
	APlayerController* Player = World->GetFirstPlayerController();
	if (!Player || !Player->PlayerCameraManager) { return; }
	const FVector Camera = Player->PlayerCameraManager->GetCameraLocation();
	// The loaded ground beats the weather's estimate from the terrain's shape.
	FVector Ground = Event.Location;
	Ground.Z = World->GetSubsystem<UVoxelTerrainSubsystem>()->GroundHeight(Ground).Get(Ground.Z);
	FString Hex;
	const FLinearColor Color = Effect.Settings->TryGetStringField(TEXT("color"), Hex) ? FLinearColor::FromSRGBColor(FColor::FromHex(Hex)) : FLinearColor::White;
	if (AVoxelLightningBolt* Bolt = World->SpawnActor<AVoxelLightningBolt>(Ground, FRotator::ZeroRotator))
	{
		Bolt->Strike(Event.Seed, Color, Camera, static_cast<float>(FVoxelSkyCore::UtcNow() - Event.Time));
	}
	Weather.Thunder(Ground, FMath::Max(Event.Strength, 0.5f));
}

void FVoxelRollEffect::Play(UVoxelWeatherSubsystem& Weather, const FVoxelWeatherEffectInfo& Effect, const FVoxelWeatherEvent& Event)
{
	Rolling.RemoveAll([](const TWeakObjectPtr<AVoxelRollingActor>& Actor) { return !Actor.IsValid(); });
	if (Rolling.Num() >= MostRolling) { return; }
	UWorld* World = Weather.GetWorld();
	const FString Model = Effect.Settings->GetStringField(TEXT("model"));
	UStaticMesh* Mesh = World->GetSubsystem<UVoxelTerrainSubsystem>()->GetPlantMesh(PaletteNumber(*World, Model));
	if (!Mesh) { return; }
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVoxelRollingActor* Actor = World->SpawnActor<AVoxelRollingActor>(Event.Location, FRotator::ZeroRotator, Parameters);
	if (!Actor) { return; }
	const TArray<TSharedPtr<FJsonValue>>& Sizes = Effect.Settings->GetArrayField(TEXT("size"));
	const float Smallest = Sizes.IsValidIndex(0) ? static_cast<float>(Sizes[0]->AsNumber()) : 1.f;
	const float Largest = Sizes.IsValidIndex(1) ? static_cast<float>(Sizes[1]->AsNumber()) : Smallest;
	const float Size = FMath::Lerp(Smallest, Largest, static_cast<float>(Event.Seed % 1000) / 999.f);
	double Lifetime = 20.0;
	Effect.Settings->TryGetNumberField(TEXT("lifetime"), Lifetime);
	Actor->Start(Mesh, Size, static_cast<float>(Lifetime));
	Rolling.Add(Actor);
}
