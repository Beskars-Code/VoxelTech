#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/PlayerStatType.g.h"
#include "VoxelStatsSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnVoxelStatChanged, const FString& /* Stat */);

/**
 * The local player's stats (health, energy, hydration) as the server holds them (my_stat).
 * What each stat is (its name, max, color and icon) comes from the player creature's
 * definition: FVoxelGameplayCore::Stats(PlayerEntity()). Read only: the server alone changes them.
 */
UCLASS()
class VOXELTECH_API UVoxelStatsSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** A stat's current value by ID (such as "health"), from 0 to its max; unset until the server sent it. */
	TOptional<float> GetValue(const FString& Stat) const;

	/** Fires with a stat's ID when its value arrives or changes on the server. */
	FOnVoxelStatChanged OnStatChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	/** Reads every my_stat row again and announces the stats whose value changed. */
	void Refresh();
	TArray<FString> ChangedStats(const TMap<FString, float>& Latest) const;

	UFUNCTION()
	void HandleInsert(const FEventContext& Context, const FPlayerStatType& NewRow);

	UFUNCTION()
	void HandleUpdate(const FEventContext& Context, const FPlayerStatType& OldRow, const FPlayerStatType& NewRow);

	UFUNCTION()
	void HandleDelete(const FEventContext& Context, const FPlayerStatType& DeletedRow);

	TMap<FString, float> Values;
	FDelegateHandle TablesReadyHandle;
};
