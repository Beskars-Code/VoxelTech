#include "Player/VoxelLocationSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ModuleBindings/Tables/PlayerLocationTable.g.h"

bool UVoxelLocationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelLocationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelLocationSubsystem::Start);
}

void UVoxelLocationSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
		if (UDbConnection* Db = Connection->GetConnection())
		{
			Db->Db->PlayerLocation->OnInsert.RemoveAll(this);
			Db->Db->PlayerLocation->OnUpdate.RemoveAll(this);
		}
	}
	Super::Deinitialize();
}

TOptional<FVector> UVoxelLocationSubsystem::GetLocation(uint32 WorldId) const
{
	if (!Location || Location->WorldId != WorldId)
	{
		return {};
	}
	return FVector(Location->X, Location->Y, Location->Z);
}

void UVoxelLocationSubsystem::Start()
{
	UDbConnection* Db = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	if (!Db->TryGetIdentity(Me))
	{
		return;
	}
	Db->Db->PlayerLocation->OnInsert.AddDynamic(this, &UVoxelLocationSubsystem::HandleInsert);
	Db->Db->PlayerLocation->OnUpdate.AddDynamic(this, &UVoxelLocationSubsystem::HandleUpdate);
	for (const FPlayerLocationType& Row : Db->Db->PlayerLocation->Iter())
	{
		Take(Row);
	}
	bReady = true;
}

void UVoxelLocationSubsystem::Take(const FPlayerLocationType& Row)
{
	if (!(Row.Identity == Me))
	{
		return;
	}
	// Compared with != so a counter that wrapped around still counts as a move.
	const bool bMoved = bReady && Row.Moves != GetMoves();
	Location = Row;
	if (bMoved)
	{
		OnMoved.Broadcast();
	}
}

void UVoxelLocationSubsystem::HandleInsert(const FEventContext& Context, const FPlayerLocationType& NewRow)
{
	Take(NewRow);
}

void UVoxelLocationSubsystem::HandleUpdate(const FEventContext& Context, const FPlayerLocationType& OldRow, const FPlayerLocationType& NewRow)
{
	Take(NewRow);
}
