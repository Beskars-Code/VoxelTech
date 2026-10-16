#include "History/VoxelHistorySubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	constexpr const TCHAR* HistorySection = TEXT("VoxelTech.History");
	constexpr const TCHAR* HistoryKey = TEXT("Items");
}

UVoxelHistorySubsystem* UVoxelHistorySubsystem::Of(const UWorld* World)
{
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UVoxelHistorySubsystem>() : nullptr;
}

void UVoxelHistorySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	GConfig->GetArray(HistorySection, HistoryKey, Items, GGameUserSettingsIni);
}

void UVoxelHistorySubsystem::Deinitialize()
{
	Save();
	Super::Deinitialize();
}

void UVoxelHistorySubsystem::Remember(const FString& Item)
{
	Items.Remove(Item);
	Items.Insert(Item, 0);
	Items.SetNum(FMath::Min(Items.Num(), MostItems));
	bUnsaved = true;
	OnChanged.Broadcast();
}

void UVoxelHistorySubsystem::Save()
{
	if (!bUnsaved)
	{
		return;
	}
	bUnsaved = false;
	GConfig->SetArray(HistorySection, HistoryKey, Items, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}
