#include "Dev/Control/VoxelDevActions.h"

#include "Building/VoxelBuildingComponent.h"
#include "Dev/VoxelDevStage.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Entity/VoxelMotionComponent.h"
#include "GameFramework/PlayerController.h"
#include "Player/VoxelCharacter.h"
#include "Player/VoxelLocationSubsystem.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "Map/VoxelMapSubsystem.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "ModuleBindings/Tables/PlayerLocationTable.g.h"
#include "UI/VoxelScreenSubsystem.h"

// The engine's running averages, as its frame-rate chart shows them.
extern ENGINE_API float GAverageFPS;
extern ENGINE_API float GAverageMS;

namespace
{
	void AppendTerrainState(const UWorld& World, TArray<FString>& Lines)
	{
		const auto* Terrain = World.GetSubsystem<UVoxelTerrainSubsystem>();
		Lines.Add(FString::Printf(TEXT("map detailed data: %d/90000"), Terrain->MapKnownBlockColumns()));
		Lines.Add(FString::Printf(TEXT("terrain generation: %d pending, %d running"), Terrain->GenerationPending(), Terrain->GenerationRunning()));
		const auto* Map = World.GetSubsystem<UVoxelMapSubsystem>();
		Lines.Add(FString::Printf(TEXT("map drawn data: %d/90000, %d jobs"), Map->KnownBlockColumns(), Map->PendingJobs()));
		const auto* Link = World.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
		Lines.Add(FString::Printf(TEXT("connection tables ready: %s"), Link->AreTablesReady() ? TEXT("yes") : TEXT("no")));
		UDbConnection* Db = Link->GetConnection();
		FSpacetimeDBIdentity Me;
		if (!Db || !Db->TryGetIdentity(Me)) { return; }
		const auto Location = Db->Db->PlayerLocation->Identity->Find(Me);
		Lines.Add(FString::Printf(TEXT("server position: %.2f %.2f %.2f (moves %u)"), Location.X, Location.Y, Location.Z, Location.Moves));
	}

	/** One "key: value" line per fact about the player and the frame rate. */
	FVoxelDevOutcome DescribeState(FVoxelDevSession& Session)
	{
		const UWorld& World = *Session.World;
		const APlayerController* Player = World.GetFirstPlayerController();
		const AVoxelCharacter* Character = VoxelDevStage::FindCharacter(World);
		if (!Player || !Character) { return FVoxelDevOutcome::Fail(TEXT("no player yet")); }
		TArray<FString> Lines;
		// Unreal's X, Y, Z are the world's x, z and height.
		const FVector Blocks = Character->GetActorLocation() / FVoxelTerrainCore::BlockSize;
		Lines.Add(FString::Printf(TEXT("position: %.2f %.2f %.2f"), Blocks.X, Blocks.Z, Blocks.Y));
		const FRotator View = Player->GetControlRotation();
		Lines.Add(FString::Printf(TEXT("look: %.1f %.1f"), View.Yaw, View.GetNormalized().Pitch));
		Lines.Add(FString::Printf(TEXT("camera: %s"), Player->GetViewTarget() == Character ? TEXT("player") : TEXT("fixed")));
		Lines.Add(FString::Printf(TEXT("arrived: %s"), Character->HasArrived() ? TEXT("yes") : TEXT("no")));
		Lines.Add(FString::Printf(TEXT("moves: %u"), World.GetSubsystem<UVoxelLocationSubsystem>()->GetMoves()));
		AppendTerrainState(World, Lines);
		if (const UVoxelMotionComponent* Motion = Character->FindComponentByClass<UVoxelMotionComponent>())
		{
			Lines.Add(FString::Printf(TEXT("flying: %s"), Motion->IsFlying() ? TEXT("yes") : TEXT("no")));
			Lines.Add(FString::Printf(TEXT("on ground: %s"), Motion->IsOnGround() ? TEXT("yes") : TEXT("no")));
		}
		if (const UVoxelBuildingComponent* Building = Character->FindComponentByClass<UVoxelBuildingComponent>())
		{
			Lines.Add(FString::Printf(TEXT("slot: %d"), Building->GetSelectedSlot()));
			const TOptional<UVoxelBuildingComponent::FTarget>& Target = Building->GetTarget();
			Lines.Add(Target ? FString::Printf(TEXT("aimed block: %d %d %d"), Target->Block.X, Target->Block.Y, Target->Block.Z) : TEXT("aimed block: none"));
		}
		const UVoxelScreenSubsystem* Screens = Player->GetLocalPlayer()->GetSubsystem<UVoxelScreenSubsystem>();
		Lines.Add(FString::Printf(TEXT("screen open: %s"), Screens->IsOpen() ? TEXT("yes") : TEXT("no")));
		Lines.Add(FString::Printf(TEXT("fps: %.1f (%.2f ms)"), GAverageFPS, GAverageMS));
		return FVoxelDevOutcome::Ok(FString::Join(Lines, TEXT("\n")));
	}
}

void AddStateActions(FVoxelDevActions& Actions)
{
	Actions.Add(TEXT("state"), TEXT("(position, look, camera, moves, flying, hotbar slot, aimed block, open screen, fps)"),
		[](const FString& Arguments, FString& Error) -> TUniquePtr<IVoxelDevAction>
		{
			return MakeUnique<FVoxelDevInstantAction>([](FVoxelDevSession& Session) { return DescribeState(Session); });
		});
}
