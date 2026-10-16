#include "Terrain/VoxelWaterViewActor.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/PostProcessComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Terrain/VoxelTerrainSubsystem.h"

AVoxelWaterViewActor::AVoxelWaterViewActor()
{
	PrimaryActorTick.bCanEverTick = true;
	Underwater = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Underwater"));
	RootComponent = Underwater;
	Underwater->bUnbound = true;
	Underwater->BlendWeight = 0.f;

	FPostProcessSettings& Settings = Underwater->Settings;
	Settings.bOverride_SceneColorTint = true;
	Settings.SceneColorTint = FLinearColor(0.35f, 0.62f, 0.85f);
	Settings.bOverride_VignetteIntensity = true;
	Settings.VignetteIntensity = 0.8f;
	Settings.bOverride_DepthOfFieldFocalDistance = true;
	Settings.DepthOfFieldFocalDistance = 150.f;
	Settings.bOverride_DepthOfFieldDepthBlurAmount = true;
	Settings.DepthOfFieldDepthBlurAmount = 0.6f;
	Settings.bOverride_DepthOfFieldDepthBlurRadius = true;
	Settings.DepthOfFieldDepthBlurRadius = 6.f;
}

void AVoxelWaterViewActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	if (!Player || !Player->PlayerCameraManager || !Terrain)
	{
		return;
	}
	const bool bUnderwater = Terrain->IsLiquidAt(Player->PlayerCameraManager->GetCameraLocation());
	Underwater->BlendWeight = bUnderwater ? 1.f : 0.f;
}
