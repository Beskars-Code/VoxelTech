#include "Player/VoxelStatsSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ModuleBindings/Tables/MyStatTable.g.h"

namespace
{
	UDbConnection* ConnectionOf(const UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Connection ? Connection->GetConnection() : nullptr;
	}
}

bool UVoxelStatsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelStatsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelStatsSubsystem::Start);
}

void UVoxelStatsSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
	}
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Db->MyStat->OnInsert.RemoveAll(this);
		Db->Db->MyStat->OnUpdate.RemoveAll(this);
		Db->Db->MyStat->OnDelete.RemoveAll(this);
	}
	Super::Deinitialize();
}

void UVoxelStatsSubsystem::Start()
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	if (!Db)
	{
		return;
	}
	Db->Db->MyStat->OnInsert.AddDynamic(this, &UVoxelStatsSubsystem::HandleInsert);
	Db->Db->MyStat->OnUpdate.AddDynamic(this, &UVoxelStatsSubsystem::HandleUpdate);
	Db->Db->MyStat->OnDelete.AddDynamic(this, &UVoxelStatsSubsystem::HandleDelete);
	Refresh();
}

TOptional<float> UVoxelStatsSubsystem::GetValue(const FString& Stat) const
{
	const float* Value = Values.Find(Stat);
	return Value ? TOptional<float>(*Value) : TOptional<float>();
}

void UVoxelStatsSubsystem::Refresh()
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	if (!Db)
	{
		return;
	}
	// A view sends a changed row as a delete and an insert: reading every row keeps the values right in any order.
	TMap<FString, float> Latest;
	for (const FPlayerStatType& Row : Db->Db->MyStat->Iter())
	{
		Latest.Add(Row.Stat, Row.Value);
	}
	const TArray<FString> Changed = ChangedStats(Latest);
	Values = MoveTemp(Latest);
	for (const FString& Stat : Changed)
	{
		OnStatChanged.Broadcast(Stat);
	}
}

TArray<FString> UVoxelStatsSubsystem::ChangedStats(const TMap<FString, float>& Latest) const
{
	TArray<FString> Changed;
	for (const TPair<FString, float>& Stat : Latest)
	{
		const float* Known = Values.Find(Stat.Key);
		if (!Known || *Known != Stat.Value)
		{
			Changed.Add(Stat.Key);
		}
	}
	return Changed;
}

void UVoxelStatsSubsystem::HandleInsert(const FEventContext& Context, const FPlayerStatType& NewRow)
{
	Refresh();
}

void UVoxelStatsSubsystem::HandleUpdate(const FEventContext& Context, const FPlayerStatType& OldRow, const FPlayerStatType& NewRow)
{
	Refresh();
}

void UVoxelStatsSubsystem::HandleDelete(const FEventContext& Context, const FPlayerStatType& DeletedRow)
{
	Refresh();
}
