#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "Dev/Control/VoxelDevQueue.h"
#include "VoxelDevControlSubsystem.generated.h"

class FVoxelDevActions;
class FVoxelDevServer;

/** What GET /status reports. */
struct FVoxelDevStatus
{
	/** The player has arrived in the world, so actions that need them can run. */
	bool bReady = false;
	TOptional<int32> Running;
	int32 Queued = 0;
};

/**
 * Lets agents act in a running game for testing, off unless -VoxelDevControl is on the command line, and never in
 * shipping builds. A web server on this computer only (127.0.0.1, port 8590 or -VoxelDevControlPort=N) takes jobs of
 * action lines ("chat /tp me 0 260 0", "wait 3", "screenshot spot"); they run one action at a time, in order.
 * -VoxelDevControlIdleQuit=N quits the game after N seconds with no request, even with a job still running.
 * Tools/game.ps1 is the agents' side.
 */
UCLASS()
class VOXELTECH_API UVoxelDevControlSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	virtual void Tick(float DeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override { return Server.IsValid(); }
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelDevControlSubsystem, STATGROUP_Tickables); }

	/** Queues a job of action lines; unset with Error when one cannot be built (nothing is queued then). */
	TOptional<int32> Queue(const TArray<FString>& Lines, FString& Error);
	const FVoxelDevJob* FindJob(int32 Id) const { return Jobs.Find(Id); }
	/** Stops the running action and drops every queued job. */
	void Cancel();
	FVoxelDevStatus GetStatus() const;
	/** One "name usage" line per action. */
	FString DescribeActions() const;
	/** Any request counts as activity for -VoxelDevControlIdleQuit. */
	void NoteRequest() { LastRequest = FPlatformTime::Seconds(); }

private:
	void QuitWhenIdle();

	// Shared pointers: Unreal's generated code destroys members where these types are incomplete.
	TSharedPtr<FVoxelDevActions> Actions;
	TSharedPtr<FVoxelDevServer> Server;
	FVoxelDevQueue Jobs;
	FVoxelDevSession Session;
	double IdleQuitSeconds = 0;
	double LastRequest = 0;
};
