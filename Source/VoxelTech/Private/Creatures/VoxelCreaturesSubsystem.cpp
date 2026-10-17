#include "Creatures/VoxelCreaturesSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Creatures/VoxelCreatureActor.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "ModuleBindings/Tables/CreatureTable.g.h"
#include "Terrain/VoxelTerrainSubsystem.h"

namespace
{
	/** How often the actors are brought in line with the table. */
	constexpr float SyncSeconds = 0.25f;
}

bool UVoxelCreaturesSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelCreaturesSubsystem::Deinitialize()
{
	for (const TPair<uint64, TObjectPtr<AVoxelCreatureActor>>& Pair : Actors)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->Destroy();
		}
	}
	Actors.Reset();
	Super::Deinitialize();
}

TStatId UVoxelCreaturesSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelCreaturesSubsystem, STATGROUP_Tickables);
}

void UVoxelCreaturesSubsystem::Tick(float DeltaTime)
{
	SinceSync += DeltaTime;
	if (SinceSync < SyncSeconds)
	{
		return;
	}
	SinceSync = 0.f;
	Sync();
}

void UVoxelCreaturesSubsystem::Sync()
{
	UVoxelConnectionSubsystem* Connection = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Connection->GetConnection();
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!Db || !Connection->AreTablesReady() || !Core)
	{
		return;
	}
	const uint32 WorldId = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldId();
	TSet<uint64> Seen;
	for (const FCreatureType& Row : Db->Db->Creature->Iter())
	{
		const TOptional<uint32> Entity = Core->EntityIndex(Row.Entity);
		if (Row.WorldId != WorldId || !Entity)
		{
			continue;
		}
		Seen.Add(Row.Id);
		TObjectPtr<AVoxelCreatureActor>& Actor = Actors.FindOrAdd(Row.Id);
		if (!IsValid(Actor))
		{
			const FVector At = FVoxelMotion::ToUnreal(FVector(Row.X, Row.Y, Row.Z));
			Actor = GetWorld()->SpawnActor<AVoxelCreatureActor>(At, FRotator(0.f, Row.Yaw, 0.f));
		}
		if (Actor && Actor->GetShownCore() != Core)
		{
			Actor->Show(*Core, *Entity, Row.Look, Row.Seed);
		}
	}
	for (auto It = Actors.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			if (IsValid(It.Value()))
			{
				It.Value()->Destroy();
			}
			It.RemoveCurrent();
		}
	}
}
