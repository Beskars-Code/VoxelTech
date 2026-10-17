#include "Dev/Control/VoxelDevActions.h"

#include "Algo/AllOf.h"
#include "Chat/VoxelChatSubsystem.h"
#include "Dev/VoxelDevStage.h"
#include "Engine/World.h"
#include "Entity/VoxelMotionComponent.h"
#include "Player/VoxelCharacter.h"
#include "Player/VoxelLocationSubsystem.h"
#include "Terrain/VoxelTerrainCore.h"

namespace
{
	/** A command's answer comes back within this long, unless the database is writing a snapshot. */
	constexpr double ReplySeconds = 10.0;
	/** A move waits up to this long: the database holds every move while it writes a snapshot (134 s seen). */
	constexpr double LandSeconds = 180.0;
	/** After arriving, how long the player may take to fall onto the ground below. */
	constexpr double SettleSeconds = 10.0;

	/** Sends a chat line; a command (/...) waits for its answer and fails when the server refused it. */
	class FChatAction final : public IVoxelDevAction
	{
	public:
		explicit FChatAction(FString InLine) : Line(MoveTemp(InLine)) {}

		virtual TOptional<FVoxelDevOutcome> Tick(FVoxelDevSession& Session, float DeltaSeconds) override
		{
			UVoxelChatSubsystem* Chat = Session.World->GetSubsystem<UVoxelChatSubsystem>();
			if (!Ticket)
			{
				Ticket = Chat->Send(Line);
				if (!Ticket) { return FVoxelDevOutcome::Fail(TEXT("not connected to the server")); }
				if (!Line.StartsWith(TEXT("/"))) { return FVoxelDevOutcome::Ok(TEXT("sent")); }
				return {};
			}
			if (const FVoxelChatAnswer* Answer = Chat->FindAnswer(Ticket))
			{
				return Answer->bRefused ? FVoxelDevOutcome::Fail(Answer->Text) : FVoxelDevOutcome::Ok(Answer->Text);
			}
			Waited += DeltaSeconds;
			if (Waited < ReplySeconds) { return {}; }
			return FVoxelDevOutcome::Ok(TEXT("sent, no answer yet (the database may be writing a snapshot)"));
		}

	private:
		FString Line;
		uint32 Ticket = 0;
		double Waited = 0;
	};

	/** /tp me x y z, then waits until the move has come back, the player has arrived and stands (or flies) there. */
	class FTeleportAction final : public IVoxelDevAction
	{
	public:
		explicit FTeleportAction(FString InSpot) : Spot(MoveTemp(InSpot)) {}

		virtual TOptional<FVoxelDevOutcome> Tick(FVoxelDevSession& Session, float DeltaSeconds) override
		{
			const UWorld& World = *Session.World;
			if (!Ticket)
			{
				MovesBefore = World.GetSubsystem<UVoxelLocationSubsystem>()->GetMoves();
				Ticket = Session.World->GetSubsystem<UVoxelChatSubsystem>()->Send(TEXT("/tp me ") + Spot);
				if (!Ticket) { return FVoxelDevOutcome::Fail(TEXT("not connected to the server")); }
				return {};
			}
			Waited += DeltaSeconds;
			const FVoxelChatAnswer* Answer = World.GetSubsystem<UVoxelChatSubsystem>()->FindAnswer(Ticket);
			if (Answer && Answer->bRefused) { return FVoxelDevOutcome::Fail(Answer->Text); }
			if (!ArrivedAt && VoxelDevStage::HasLandedSince(World, MovesBefore)) { ArrivedAt = Waited; }
			if (ArrivedAt && (IsStanding(World) || Waited - *ArrivedAt > SettleSeconds)) { return FVoxelDevOutcome::Ok(Where(World)); }
			if (ArrivedAt || Waited < LandSeconds) { return {}; }
			return FVoxelDevOutcome::Fail(FString::Printf(TEXT("no arrival after %.0f s (is worldgen --follow running? is the database writing a snapshot?)"), LandSeconds));
		}

	private:
		static bool IsStanding(const UWorld& World)
		{
			const AVoxelCharacter* Character = VoxelDevStage::FindCharacter(World);
			const UVoxelMotionComponent* Motion = Character ? Character->FindComponentByClass<UVoxelMotionComponent>() : nullptr;
			return !Motion || Motion->IsOnGround() || Motion->IsFlying();
		}

		static FString Where(const UWorld& World)
		{
			const AVoxelCharacter* Character = VoxelDevStage::FindCharacter(World);
			if (!Character) { return TEXT("landed"); }
			// Unreal's X, Y, Z are the world's x, z and height.
			const FVector Blocks = Character->GetActorLocation() / FVoxelTerrainCore::BlockSize;
			return FString::Printf(TEXT("landed at %.1f %.1f %.1f"), Blocks.X, Blocks.Z, Blocks.Y);
		}

		FString Spot;
		uint32 Ticket = 0;
		uint32 MovesBefore = 0;
		double Waited = 0;
		TOptional<double> ArrivedAt;
	};
}

void AddChatActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("chat"), TEXT("<message or /command> (a command waits up to 10 s for its answer, and fails when refused)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			if (Arguments.IsEmpty()) { return nullptr; }
			return MakeUnique<FChatAction>(Arguments);
		});
	Actions.Add(TEXT("tp"), TEXT("<x> <height> <z> (blocks; waits until the player has landed, up to 180 s)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			TArray<FString> Parts;
			Arguments.ParseIntoArrayWS(Parts);
			if (Parts.Num() != 3 || !Algo::AllOf(Parts, [](const FString& Part) { return Part.IsNumeric(); })) { return nullptr; }
			return MakeUnique<FTeleportAction>(Arguments);
		});
}
