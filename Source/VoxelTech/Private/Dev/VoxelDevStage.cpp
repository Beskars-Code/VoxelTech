#include "Dev/VoxelDevStage.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Player/VoxelCharacter.h"
#include "Player/VoxelLocationSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelDevStage, Log, All);

bool VoxelDevStage::ParseSpot(const FString& Spot, FVector& Location, FRotator& Rotation)
{
	TArray<FString> Parts;
	Spot.ParseIntoArray(Parts, TEXT(","));
	if (Parts.Num() != 5) { return false; }
	for (const FString& Part : Parts)
	{
		if (!Part.IsNumeric()) { return false; }
	}
	const double Size = 100.0;
	Location = FVector(FCString::Atod(*Parts[0]) * Size, FCString::Atod(*Parts[2]) * Size, FCString::Atod(*Parts[1]) * Size);
	Rotation = FRotator(FCString::Atod(*Parts[4]), FCString::Atod(*Parts[3]), 0.0);
	return true;
}

bool VoxelDevStage::ViewFrom(APlayerController& Player, TWeakObjectPtr<ACameraActor>& Camera, const FVector& Location, const FRotator& Rotation)
{
	if (!Camera.IsValid())
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags |= RF_Transient;
		Camera = Player.GetWorld()->SpawnActor<ACameraActor>(Location, Rotation, Parameters);
		if (!Camera.IsValid()) { return false; }
		Camera->GetCameraComponent()->SetFieldOfView(FixedCameraFieldOfView);
	}
	Camera->SetActorLocationAndRotation(Location, Rotation);
	Player.SetViewTarget(Camera.Get());
	return true;
}

bool VoxelDevStage::IsSkyTime(const FString& Time)
{
	FString Hours, Minutes;
	return Time == TEXT("clock") || (Time.Split(TEXT(":"), &Hours, &Minutes) && Hours.IsNumeric() && Minutes.IsNumeric());
}

void VoxelDevStage::HoldSkyAt(const FString& Time)
{
	FString Hours, Minutes;
	const float Hour = Time.Split(TEXT(":"), &Hours, &Minutes) ? FCString::Atof(*Hours) + FCString::Atof(*Minutes) / 60.f : -1.f;
	IConsoleManager::Get().FindConsoleVariable(TEXT("voxel.Sky.Hour"))->Set(Hour, ECVF_SetByCode);
	UE_LOG(LogVoxelDevStage, Log, TEXT("Sky time: %s"), Hour < 0.f ? TEXT("the world's clock") : *Time);
}

AVoxelCharacter* VoxelDevStage::FindCharacter(const UWorld& World)
{
	const APlayerController* Player = World.GetFirstPlayerController();
	return Player ? Cast<AVoxelCharacter>(Player->GetPawn()) : nullptr;
}

bool VoxelDevStage::HasLandedSince(const UWorld& World, uint32 MovesBefore)
{
	if (World.GetSubsystem<UVoxelLocationSubsystem>()->GetMoves() == MovesBefore) { return false; }
	const AVoxelCharacter* Character = FindCharacter(World);
	return !Character || Character->HasArrived();
}
