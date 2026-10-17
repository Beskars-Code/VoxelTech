#include "Dev/Control/VoxelDevActions.h"

#include "Camera/PlayerCameraManager.h"
#include "Dev/VoxelDevStage.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Player/VoxelCharacter.h"

namespace
{
	/** Looks from a fixed spot (X,Height,Z,Yaw,Pitch), or back from the player with "player". */
	FVoxelDevOutcome LookFrom(FVoxelDevSession& Session, const FString& Spot)
	{
		APlayerController* Player = Session.World->GetFirstPlayerController();
		if (!Player) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
		if (Spot == TEXT("player"))
		{
			Player->SetViewTarget(Player->GetPawn());
			return FVoxelDevOutcome::Ok(TEXT("looking from the player"));
		}
		FVector Location;
		FRotator Rotation;
		VoxelDevStage::ParseSpot(Spot, Location, Rotation);
		if (!VoxelDevStage::ViewFrom(*Player, Session.Camera, Location, Rotation)) { return FVoxelDevOutcome::Fail(TEXT("could not place a camera")); }
		// Exposure jumps to the new view instead of adapting over seconds.
		if (Player->PlayerCameraManager) { Player->PlayerCameraManager->SetGameCameraCutThisFrame(); }
		return FVoxelDevOutcome::Ok(TEXT("camera at ") + Spot);
	}

	TOptional<EVoxelView> ReadView(const FString& Name)
	{
		if (Name == TEXT("first")) { return EVoxelView::FirstPerson; }
		if (Name == TEXT("behind")) { return EVoxelView::Behind; }
		if (Name == TEXT("front")) { return EVoxelView::Front; }
		return {};
	}
}

void AddViewActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("camera"), TEXT("<x>,<height>,<z>,<yaw>,<pitch> | player (blocks and degrees; the player stays where they are)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			FVector Location;
			FRotator Rotation;
			if (Arguments != TEXT("player") && !VoxelDevStage::ParseSpot(Arguments, Location, Rotation)) { return nullptr; }
			return MakeUnique<FVoxelDevInstantAction>([Arguments](FVoxelDevSession& Session) { return LookFrom(Session, Arguments); });
		});
	Actions.Add(TEXT("look"), TEXT("<yaw> <pitch> (degrees; the player's view, negative pitch looks down)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			FString Yaw, Pitch;
			if (!Arguments.Split(TEXT(" "), &Yaw, &Pitch) || !Yaw.IsNumeric() || !Pitch.TrimStart().IsNumeric()) { return nullptr; }
			const FRotator Rotation(FCString::Atod(*Pitch.TrimStart()), FCString::Atod(*Yaw), 0.0);
			return MakeUnique<FVoxelDevInstantAction>([Rotation](FVoxelDevSession& Session)
			{
				APlayerController* Player = Session.World->GetFirstPlayerController();
				if (!Player) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
				Player->SetControlRotation(Rotation);
				return FVoxelDevOutcome::Ok();
			});
		});
	Actions.Add(TEXT("view"), TEXT("first | behind | front"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		const TOptional<EVoxelView> View = ReadView(Arguments);
		if (!View) { return nullptr; }
		return MakeUnique<FVoxelDevInstantAction>([View = *View](FVoxelDevSession& Session)
		{
			AVoxelCharacter* Character = VoxelDevStage::FindCharacter(*Session.World);
			if (!Character) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
			Character->SetView(View);
			return FVoxelDevOutcome::Ok();
		});
	});
	Actions.Add(TEXT("time"), TEXT("<hh:mm> | clock (holds the sky on this machine only; clock follows the world's clock)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			if (!VoxelDevStage::IsSkyTime(Arguments)) { return nullptr; }
			return MakeUnique<FVoxelDevInstantAction>([Arguments](FVoxelDevSession&)
			{
				VoxelDevStage::HoldSkyAt(Arguments);
				return FVoxelDevOutcome::Ok();
			});
		});
}
