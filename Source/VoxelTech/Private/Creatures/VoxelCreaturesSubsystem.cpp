#include "Creatures/VoxelCreaturesSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Creatures/VoxelCreatureActor.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "ModuleBindings/Tables/CreatureRouteTable.g.h"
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
	if (SinceSync >= SyncSeconds)
	{
		SinceSync = 0.f;
		Sync();
	}
	FollowRoutes();
}

void UVoxelCreaturesSubsystem::FollowRoutes()
{
	UVoxelConnectionSubsystem* Connection = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Connection->GetConnection();
	if (!Db || !Connection->AreTablesReady() || Actors.IsEmpty())
	{
		return;
	}
	const FString WorldType = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldType();
	for (const TPair<uint64, TObjectPtr<AVoxelCreatureActor>>& Pair : Actors)
	{
		const FCreatureRouteType Row = Db->Db->CreatureRoute->CreatureId->Find(Pair.Key);
		if (IsValid(Pair.Value) && Row.CreatureId == Pair.Key)
		{
			Pair.Value->Follow(Row, WorldType);
		}
	}
}

AVoxelCreatureActor* UVoxelCreaturesSubsystem::FindAimed(const FVector& From, const FVector& Direction, double Reach, double& OutDistance) const
{
	AVoxelCreatureActor* Nearest = nullptr;
	OutDistance = Reach;
	for (const TPair<uint64, TObjectPtr<AVoxelCreatureActor>>& Pair : Actors)
	{
		AVoxelCreatureActor* Actor = Pair.Value;
		if (!IsValid(Actor) || Actor->IsDying())
		{
			continue;
		}
		const FBox Box = Actor->GetHitbox();
		if (!Box.IsValid)
		{
			continue;
		}
		// Where the line enters the box: the latest of the three axes' entries, before the earliest exit.
		double Enter = 0.0;
		double Leave = OutDistance;
		for (int32 Axis = 0; Axis < 3 && Enter <= Leave; ++Axis)
		{
			if (FMath::IsNearlyZero(Direction[Axis]))
			{
				if (From[Axis] < Box.Min[Axis] || From[Axis] > Box.Max[Axis])
				{
					Enter = Leave + 1.0;
				}
				continue;
			}
			double Near = (Box.Min[Axis] - From[Axis]) / Direction[Axis];
			double Far = (Box.Max[Axis] - From[Axis]) / Direction[Axis];
			if (Near > Far)
			{
				Swap(Near, Far);
			}
			Enter = FMath::Max(Enter, Near);
			Leave = FMath::Min(Leave, Far);
		}
		if (Enter <= Leave && Enter < OutDistance)
		{
			OutDistance = Enter;
			Nearest = Actor;
		}
	}
	return Nearest;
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
		if (Actor && Actor->GetCreatureId() != Row.Id)
		{
			const FCreatureRouteType Route = Db->Db->CreatureRoute->CreatureId->Find(Row.Id);
			if (Route.CreatureId == Row.Id)
			{
				Actor->Follow(Route, GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldType());
			}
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
