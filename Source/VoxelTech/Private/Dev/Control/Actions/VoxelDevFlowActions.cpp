#include "Dev/Control/VoxelDevActions.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/StringOutputDevice.h"

namespace
{
	/** Waits some seconds, so lighting and far terrain catch up after a move or a camera change (about 3 s). */
	class FWaitAction final : public IVoxelDevAction
	{
	public:
		explicit FWaitAction(float InSeconds) : Seconds(InSeconds) {}

		virtual TOptional<FVoxelDevOutcome> Tick(FVoxelDevSession& Session, float DeltaSeconds) override
		{
			Elapsed += DeltaSeconds;
			if (Elapsed < Seconds) { return {}; }
			return FVoxelDevOutcome::Ok();
		}

	private:
		float Seconds = 0.f;
		float Elapsed = 0.f;
	};

	/** Runs a console command (a cvar, stat fps, voxel.Effects.Play ...) as typed in the game's console, and answers its output. */
	FVoxelDevOutcome RunConsole(FVoxelDevSession& Session, const FString& Command)
	{
		APlayerController* Player = Session.World->GetFirstPlayerController();
		if (Player) { return FVoxelDevOutcome::Ok(Player->ConsoleCommand(Command).TrimStartAndEnd()); }
		FStringOutputDevice Output;
		GEngine->Exec(Session.World, *Command, Output);
		return FVoxelDevOutcome::Ok(FString(Output).TrimStartAndEnd());
	}
}

void AddFlowActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("wait"), TEXT("<seconds>"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		if (!Arguments.IsNumeric()) { return nullptr; }
		return MakeUnique<FWaitAction>(FCString::Atof(*Arguments));
	});
	Actions.Add(TEXT("console"), TEXT("<console command>"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		if (Arguments.IsEmpty()) { return nullptr; }
		return MakeUnique<FVoxelDevInstantAction>([Arguments](FVoxelDevSession& Session) { return RunConsole(Session, Arguments); });
	});
	Actions.Add(TEXT("quit"), TEXT("(closes the game)"), [](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
	{
		return MakeUnique<FVoxelDevInstantAction>([](FVoxelDevSession&)
		{
			FPlatformMisc::RequestExit(false);
			return FVoxelDevOutcome::Ok(TEXT("quitting"));
		});
	});
}
