#include "Dev/Control/VoxelDevActions.h"

#include "Dev/VoxelDevStage.h"
#include "Engine/World.h"
#include "Entity/VoxelMotionComponent.h"
#include "Player/VoxelCharacter.h"

namespace
{
	/** Forward, back, left or right as seen by the player's view, flat (yaw only). */
	TOptional<FVector2D> ReadDirection(const FString& Name)
	{
		if (Name == TEXT("forward")) { return FVector2D(1.0, 0.0); }
		if (Name == TEXT("back")) { return FVector2D(-1.0, 0.0); }
		if (Name == TEXT("right")) { return FVector2D(0.0, 1.0); }
		if (Name == TEXT("left")) { return FVector2D(0.0, -1.0); }
		return {};
	}

	UVoxelMotionComponent* FindMotion(const UWorld& World)
	{
		const AVoxelCharacter* Character = VoxelDevStage::FindCharacter(World);
		return Character ? Character->FindComponentByClass<UVoxelMotionComponent>() : nullptr;
	}

	/** "<word> <seconds>" into the word and the seconds. */
	bool ReadWordAndSeconds(const FString& Arguments, FString& Word, float& Seconds)
	{
		FString Rest;
		if (!Arguments.Split(TEXT(" "), &Word, &Rest) || !Rest.TrimStart().IsNumeric()) { return false; }
		Seconds = FCString::Atof(*Rest.TrimStart());
		return true;
	}

	void Walk(FVoxelDevSession& Session, const FVector2D& Direction)
	{
		AVoxelCharacter* Character = VoxelDevStage::FindCharacter(*Session.World);
		if (!Character) { return; }
		const FRotationMatrix Yaw(FRotator(0.0, Character->GetControlRotation().Yaw, 0.0));
		Character->AddMovementInput(Yaw.GetUnitAxis(EAxis::X), Direction.X);
		Character->AddMovementInput(Yaw.GetUnitAxis(EAxis::Y), Direction.Y);
	}
}

void AddMoveActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("move"), TEXT("forward | back | left | right <seconds> (walks, or flies when flying)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			FString Name;
			float Seconds = 0.f;
			if (!ReadWordAndSeconds(Arguments, Name, Seconds)) { return nullptr; }
			const TOptional<FVector2D> Direction = ReadDirection(Name);
			if (!Direction) { return nullptr; }
			return MakeUnique<FVoxelDevTimedAction>(Seconds, [Direction = *Direction](FVoxelDevSession& Session) { Walk(Session, Direction); }, [](FVoxelDevSession&) {});
		});
	Actions.Add(TEXT("jump"), TEXT("(holds jump for a moment)"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		const auto Hold = [](bool bHeld)
		{
			return [bHeld](FVoxelDevSession& Session) { if (UVoxelMotionComponent* Motion = FindMotion(*Session.World)) { Motion->SetJumpHeld(bHeld); } };
		};
		return MakeUnique<FVoxelDevTimedAction>(0.2f, Hold(true), Hold(false));
	});
	Actions.Add(TEXT("fly"), TEXT("on | off (the server must allow flying: creative or /fly)"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		if (Arguments != TEXT("on") && Arguments != TEXT("off")) { return nullptr; }
		const bool bFly = Arguments == TEXT("on");
		return MakeUnique<FVoxelDevInstantAction>([bFly](FVoxelDevSession& Session)
		{
			UVoxelMotionComponent* Motion = FindMotion(*Session.World);
			if (!Motion) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
			Motion->SetFlying(bFly);
			return FVoxelDevOutcome::Ok();
		});
	});
	Actions.Add(TEXT("rise"), TEXT("up | down <seconds> (while flying)"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		FString Way;
		float Seconds = 0.f;
		if (!ReadWordAndSeconds(Arguments, Way, Seconds) || (Way != TEXT("up") && Way != TEXT("down"))) { return nullptr; }
		const float Rise = Way == TEXT("up") ? 1.f : -1.f;
		const auto Set = [](float Value)
		{
			return [Value](FVoxelDevSession& Session) { if (UVoxelMotionComponent* Motion = FindMotion(*Session.World)) { Motion->SetRise(Value); } };
		};
		return MakeUnique<FVoxelDevTimedAction>(Seconds, Set(Rise), Set(0.f));
	});
}
