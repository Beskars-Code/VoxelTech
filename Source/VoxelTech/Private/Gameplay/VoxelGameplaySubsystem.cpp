#include "Gameplay/VoxelGameplaySubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "ModuleBindings/Tables/DefinitionFileTable.g.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelGameplay, Log, All);

bool UVoxelGameplaySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelGameplaySubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Build();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelGameplaySubsystem::Build);
}

void UVoxelGameplaySubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
	}
	Core.Reset();
	Super::Deinitialize();
}

void UVoxelGameplaySubsystem::Build()
{
	UDbConnection* Connection = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	FString Error;
	Core = FVoxelGameplayCore::Create(Connection->Db->DefinitionFile->Iter(), Connection->Db->BlockPalette->Iter(), Error);
	if (!Core)
	{
		UE_LOG(LogVoxelGameplay, Error, TEXT("The server sent a broken definition: %s"), *Error);
		return;
	}
	UE_LOG(LogVoxelGameplay, Log, TEXT("Gameplay ready: player is creature %u"), Core->PlayerEntity());
	OnReady.Broadcast();
}
