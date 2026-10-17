#pragma once

#include "CoreMinimal.h"
#include "Dev/Control/VoxelDevAction.h"

class FVoxelDevActions;

enum class EVoxelDevJobState : uint8 { Queued, Running, Done, Failed, Cancelled };

/** A line of a job that has ended, with its outcome. */
struct FVoxelDevStep
{
	FString Line;
	FVoxelDevOutcome Outcome;
};

/** What one request queued: its action lines, run in order; a failed action ends the job. */
struct FVoxelDevJob
{
	int32 Id = 0;
	EVoxelDevJobState State = EVoxelDevJobState::Queued;
	TArray<FString> Lines;
	/** The lines' actions, released when the job ends. */
	TArray<TUniquePtr<IVoxelDevAction>> Actions;
	/** The lines that have ended, first to last. */
	TArray<FVoxelDevStep> Steps;
};

/** Agents' jobs, run one action at a time: every action of a job in order, then the next job. */
class FVoxelDevQueue
{
public:
	/** Queues a job, or none when a line names no action or has wrong arguments (Error says which line). */
	TOptional<int32> Add(const FVoxelDevActions& Actions, const TArray<FString>& Lines, FString& Error);

	/** Advances the running action by one frame. */
	void Tick(FVoxelDevSession& Session, float DeltaSeconds);

	/** Stops the running action and drops every queued job. */
	void Cancel(FVoxelDevSession& Session);

	/** A job by id, while it is among the last ones kept. */
	const FVoxelDevJob* Find(int32 Id) const;

	/** The job running now, and how many wait after it. */
	TOptional<int32> GetRunning() const;
	int32 CountQueued() const;

private:
	FVoxelDevJob* FindNext();
	void Finish(FVoxelDevJob& Job, EVoxelDevJobState State);
	void ForgetOldJobs();

	/** Oldest first; ended jobs stay a while so their results can be read. */
	TArray<TUniquePtr<FVoxelDevJob>> Jobs;
	int32 NextId = 1;
};
