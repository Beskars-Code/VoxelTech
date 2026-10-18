#include "Player/VoxelAbilitiesSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ModuleBindings/Tables/PlayerAbilitiesTable.g.h"

bool UVoxelAbilitiesSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

float UVoxelAbilitiesSubsystem::GetSpeedMultiplier() const
{
	// 1 until the server's row arrives.
	return FMath::Max<float>(Abilities.Speed, 1.f);
}

void UVoxelAbilitiesSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelAbilitiesSubsystem::Start);
}

void UVoxelAbilitiesSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
		if (UDbConnection* Db = Connection->GetConnection())
		{
			Db->Db->PlayerAbilities->OnInsert.RemoveAll(this);
			Db->Db->PlayerAbilities->OnUpdate.RemoveAll(this);
		}
	}
	Super::Deinitialize();
}

void UVoxelAbilitiesSubsystem::Start()
{
	UDbConnection* Db = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	if (!Db->TryGetIdentity(Me))
	{
		return;
	}
	Db->Db->PlayerAbilities->OnInsert.AddDynamic(this, &UVoxelAbilitiesSubsystem::HandleInsert);
	Db->Db->PlayerAbilities->OnUpdate.AddDynamic(this, &UVoxelAbilitiesSubsystem::HandleUpdate);
	for (const FPlayerAbilitiesType& Row : Db->Db->PlayerAbilities->Iter())
	{
		Take(Row);
	}
}

void UVoxelAbilitiesSubsystem::Take(const FPlayerAbilitiesType& Row)
{
	if (Row.Identity == Me)
	{
		Abilities = Row;
		OnChanged.Broadcast();
	}
}

void UVoxelAbilitiesSubsystem::HandleInsert(const FEventContext& Context, const FPlayerAbilitiesType& NewRow)
{
	Take(NewRow);
}

void UVoxelAbilitiesSubsystem::HandleUpdate(const FEventContext& Context, const FPlayerAbilitiesType& OldRow, const FPlayerAbilitiesType& NewRow)
{
	Take(NewRow);
}
