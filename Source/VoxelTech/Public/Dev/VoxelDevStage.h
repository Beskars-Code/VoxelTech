#pragma once

#include "CoreMinimal.h"

class ACameraActor;
class APlayerController;
class AVoxelCharacter;
class UWorld;

/** Setting up a view for checks, shared by the playtest flags and the agents' dev control. */
namespace VoxelDevStage
{
	/** Fixed cameras (-VoxelPlaytestCamera, shots and the dev control's camera) see this wide, in degrees. */
	constexpr float FixedCameraFieldOfView = 90.f;

	/** X,Height,Z,Yaw,Pitch in blocks and degrees, to Unreal's X (east), Y (south), Z (up) in centimeters and a rotation. */
	VOXELTECH_API bool ParseSpot(const FString& Spot, FVector& Location, FRotator& Rotation);

	/**
	 * Looks from a fixed spot through Camera, placing it (FixedCameraFieldOfView wide) the first time; the player stays
	 * where they are. False when no camera could be placed.
	 */
	VOXELTECH_API bool ViewFrom(APlayerController& Player, TWeakObjectPtr<ACameraActor>& Camera, const FVector& Location, const FRotator& Rotation);

	/** Whether Time is hh:mm or clock. */
	VOXELTECH_API bool IsSkyTime(const FString& Time);

	/** Holds the sky at Time (hh:mm) on this machine; clock (anything without a colon) follows the world's clock (/time). */
	VOXELTECH_API void HoldSkyAt(const FString& Time);

	/** The local player's character, if it has spawned. */
	VOXELTECH_API AVoxelCharacter* FindCharacter(const UWorld& World);

	/** The player stands where a move asked after MovesBefore put them: the move has come back and they have arrived. */
	VOXELTECH_API bool HasLandedSince(const UWorld& World, uint32 MovesBefore);
}
