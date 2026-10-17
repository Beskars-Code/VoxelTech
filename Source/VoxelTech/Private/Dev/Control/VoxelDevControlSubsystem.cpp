#include "Dev/Control/VoxelDevControlSubsystem.h"

#include "Dev/Control/VoxelDevActions.h"
#include "Dev/Control/VoxelDevServer.h"
#include "Dev/VoxelDevStage.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Player/VoxelCharacter.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelDevControl, Log, All);

namespace
{
	constexpr uint32 DefaultPort = 8590;
}

bool UVoxelDevControlSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
#if UE_BUILD_SHIPPING
	return false;
#else
	return FParse::Param(FCommandLine::Get(), TEXT("VoxelDevControl"));
#endif
}

void UVoxelDevControlSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	uint32 Port = DefaultPort;
	FParse::Value(FCommandLine::Get(), TEXT("VoxelDevControlPort="), Port);
	FParse::Value(FCommandLine::Get(), TEXT("VoxelDevControlIdleQuit="), IdleQuitSeconds);
	Actions = MakeShared<FVoxelDevActions>();
	Server = FVoxelDevServer::Start(*this, Port);
	NoteRequest();
	if (!Server)
	{
		UE_LOG(LogVoxelDevControl, Error, TEXT("Dev control: port %u is taken (another game?), agents cannot reach this one"), Port);
		return;
	}
	UE_LOG(LogVoxelDevControl, Log, TEXT("Dev control: listening on http://127.0.0.1:%u%s"), Port,
		IdleQuitSeconds > 0 ? *FString::Printf(TEXT(", quits after %.0f s idle"), IdleQuitSeconds) : TEXT(""));
}

void UVoxelDevControlSubsystem::Deinitialize()
{
	Cancel();
	Server.Reset();
	Super::Deinitialize();
}

void UVoxelDevControlSubsystem::Tick(float DeltaTime)
{
	Session.World = GetGameInstance()->GetWorld();
	if (!Session.World) { return; }
	Jobs.Tick(Session, DeltaTime);
	QuitWhenIdle();
}

TOptional<int32> UVoxelDevControlSubsystem::Queue(const TArray<FString>& Lines, FString& Error)
{
	return Jobs.Add(*Actions, Lines, Error);
}

void UVoxelDevControlSubsystem::Cancel()
{
	Session.World = GetGameInstance()->GetWorld();
	Jobs.Cancel(Session);
}

FVoxelDevStatus UVoxelDevControlSubsystem::GetStatus() const
{
	const UWorld* World = GetGameInstance()->GetWorld();
	const AVoxelCharacter* Character = World ? VoxelDevStage::FindCharacter(*World) : nullptr;
	return {Character && Character->HasArrived(), Jobs.GetRunning(), Jobs.CountQueued()};
}

FString UVoxelDevControlSubsystem::DescribeActions() const
{
	return Actions->Describe();
}

void UVoxelDevControlSubsystem::QuitWhenIdle()
{
	// Counted from the last request even while a job runs: agents ask for their job's state while they wait, so only a
	// forgotten job (a long wait, a -NoWait job) keeps running with no request, and it must not hold the game forever.
	if (IdleQuitSeconds <= 0) { return; }
	if (FPlatformTime::Seconds() - LastRequest < IdleQuitSeconds) { return; }
	UE_LOG(LogVoxelDevControl, Log, TEXT("Dev control: no request for %.0f s, quitting"), IdleQuitSeconds);
	IdleQuitSeconds = 0;
	FPlatformMisc::RequestExit(false);
}
