#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class ACameraActor;
class UWorld;

/** How an action ended: done, with what it found, or failed, with why. */
struct FVoxelDevOutcome
{
	bool bOk = true;
	FString Text;

	static FVoxelDevOutcome Ok(FString InText = FString()) { return {true, MoveTemp(InText)}; }
	static FVoxelDevOutcome Fail(FString InText) { return {false, MoveTemp(InText)}; }
};

/** What the actions of one game share: its world and the fixed camera the camera action looks from. */
struct FVoxelDevSession
{
	UWorld* World = nullptr;
	TWeakObjectPtr<ACameraActor> Camera;
};

/**
 * One step an agent queued (chat, wait, screenshot, ...), built from the arguments on its line. Ticked once a frame,
 * from the frame it starts, until it returns its outcome. Stop runs instead when the queue is cancelled mid-action.
 */
class IVoxelDevAction
{
public:
	virtual ~IVoxelDevAction() = default;
	virtual TOptional<FVoxelDevOutcome> Tick(FVoxelDevSession& Session, float DeltaSeconds) = 0;
	virtual void Stop(FVoxelDevSession& Session) {}
};

/** Builds an action from the rest of its line; returns null and sets Error when the arguments are wrong. */
using FVoxelDevActionFactory = TFunction<TUniquePtr<IVoxelDevAction>(const FString& Arguments, FString& Error)>;

/** An action done in its first frame. */
class FVoxelDevInstantAction final : public IVoxelDevAction
{
public:
	explicit FVoxelDevInstantAction(TFunction<FVoxelDevOutcome(FVoxelDevSession&)> InRun) : Run(MoveTemp(InRun)) {}
	virtual TOptional<FVoxelDevOutcome> Tick(FVoxelDevSession& Session, float DeltaSeconds) override { return Run(Session); }

private:
	TFunction<FVoxelDevOutcome(FVoxelDevSession&)> Run;
};

/** An action that does something every frame for some seconds (walk, hold a button), then ends it. */
class FVoxelDevTimedAction final : public IVoxelDevAction
{
public:
	FVoxelDevTimedAction(float InSeconds, TFunction<void(FVoxelDevSession&)> InEachFrame, TFunction<void(FVoxelDevSession&)> InEnd)
		: Seconds(InSeconds), EachFrame(MoveTemp(InEachFrame)), End(MoveTemp(InEnd)) {}

	virtual TOptional<FVoxelDevOutcome> Tick(FVoxelDevSession& Session, float DeltaSeconds) override
	{
		if (Elapsed >= Seconds)
		{
			End(Session);
			return FVoxelDevOutcome::Ok();
		}
		EachFrame(Session);
		Elapsed += DeltaSeconds;
		return {};
	}
	virtual void Stop(FVoxelDevSession& Session) override { End(Session); }

private:
	float Seconds = 0.f;
	float Elapsed = 0.f;
	TFunction<void(FVoxelDevSession&)> EachFrame;
	TFunction<void(FVoxelDevSession&)> End;
};
