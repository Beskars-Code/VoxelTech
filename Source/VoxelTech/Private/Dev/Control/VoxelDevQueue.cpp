#include "Dev/Control/VoxelDevQueue.h"

#include "Algo/Count.h"
#include "Dev/Control/VoxelDevActions.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelDevControl, Log, All);

namespace
{
	/** Ended jobs kept for their results. */
	constexpr int32 KeptJobs = 100;

	bool HasEnded(const FVoxelDevJob& Job)
	{
		return Job.State != EVoxelDevJobState::Queued && Job.State != EVoxelDevJobState::Running;
	}
}

TOptional<int32> FVoxelDevQueue::Add(const FVoxelDevActions& Actions, const TArray<FString>& Lines, FString& Error)
{
	TUniquePtr<FVoxelDevJob> Job = MakeUnique<FVoxelDevJob>();
	for (const FString& Line : Lines)
	{
		TUniquePtr<IVoxelDevAction> Action = Actions.Build(Line, Error);
		if (!Action)
		{
			Error = FString::Printf(TEXT("line %d: %s"), Job->Lines.Num() + 1, *Error);
			return {};
		}
		Job->Lines.Add(Line);
		Job->Actions.Add(MoveTemp(Action));
	}
	if (Job->Lines.IsEmpty())
	{
		Error = TEXT("no action lines");
		return {};
	}
	Job->Id = NextId++;
	UE_LOG(LogVoxelDevControl, Log, TEXT("Job %d queued: %s"), Job->Id, *FString::Join(Job->Lines, TEXT(" | ")));
	const int32 Id = Job->Id;
	Jobs.Add(MoveTemp(Job));
	ForgetOldJobs();
	return Id;
}

void FVoxelDevQueue::Tick(FVoxelDevSession& Session, float DeltaSeconds)
{
	FVoxelDevJob* Job = FindNext();
	if (!Job) { return; }
	if (Job->State == EVoxelDevJobState::Queued)
	{
		Job->State = EVoxelDevJobState::Running;
		UE_LOG(LogVoxelDevControl, Log, TEXT("Job %d running"), Job->Id);
	}
	const int32 Index = Job->Steps.Num();
	TOptional<FVoxelDevOutcome> Outcome = Job->Actions[Index]->Tick(Session, DeltaSeconds);
	if (!Outcome) { return; }
	UE_LOG(LogVoxelDevControl, Log, TEXT("Job %d: %s: %s %s"), Job->Id, *Job->Lines[Index], Outcome->bOk ? TEXT("done") : TEXT("failed"), *Outcome->Text);
	const bool bOk = Outcome->bOk;
	Job->Steps.Add({Job->Lines[Index], MoveTemp(*Outcome)});
	if (!bOk) { Finish(*Job, EVoxelDevJobState::Failed); }
	else if (Job->Steps.Num() == Job->Lines.Num()) { Finish(*Job, EVoxelDevJobState::Done); }
}

void FVoxelDevQueue::Cancel(FVoxelDevSession& Session)
{
	for (const TUniquePtr<FVoxelDevJob>& Job : Jobs)
	{
		if (HasEnded(*Job)) { continue; }
		// At shutdown the world may be gone already, and with it what the action would let go of.
		if (Job->State == EVoxelDevJobState::Running && Session.World) { Job->Actions[Job->Steps.Num()]->Stop(Session); }
		Finish(*Job, EVoxelDevJobState::Cancelled);
	}
}

const FVoxelDevJob* FVoxelDevQueue::Find(int32 Id) const
{
	const TUniquePtr<FVoxelDevJob>* Job = Jobs.FindByPredicate([Id](const TUniquePtr<FVoxelDevJob>& Each) { return Each->Id == Id; });
	return Job ? Job->Get() : nullptr;
}

TOptional<int32> FVoxelDevQueue::GetRunning() const
{
	const TUniquePtr<FVoxelDevJob>* Job = Jobs.FindByPredicate([](const TUniquePtr<FVoxelDevJob>& Each) { return Each->State == EVoxelDevJobState::Running; });
	return Job ? TOptional<int32>((*Job)->Id) : TOptional<int32>();
}

int32 FVoxelDevQueue::CountQueued() const
{
	return Algo::CountIf(Jobs, [](const TUniquePtr<FVoxelDevJob>& Each) { return Each->State == EVoxelDevJobState::Queued; });
}

FVoxelDevJob* FVoxelDevQueue::FindNext()
{
	const TUniquePtr<FVoxelDevJob>* Job = Jobs.FindByPredicate([](const TUniquePtr<FVoxelDevJob>& Each) { return !HasEnded(*Each); });
	return Job ? Job->Get() : nullptr;
}

void FVoxelDevQueue::Finish(FVoxelDevJob& Job, EVoxelDevJobState State)
{
	Job.State = State;
	Job.Actions.Empty();
	UE_LOG(LogVoxelDevControl, Log, TEXT("Job %d %s"), Job.Id,
		State == EVoxelDevJobState::Done ? TEXT("done") : State == EVoxelDevJobState::Failed ? TEXT("failed") : TEXT("cancelled"));
}

void FVoxelDevQueue::ForgetOldJobs()
{
	int32 Ended = Algo::CountIf(Jobs, [](const TUniquePtr<FVoxelDevJob>& Each) { return HasEnded(*Each); });
	for (int32 Index = 0; Index < Jobs.Num() && Ended > KeptJobs;)
	{
		if (!HasEnded(*Jobs[Index])) { ++Index; continue; }
		Jobs.RemoveAt(Index);
		--Ended;
	}
}
