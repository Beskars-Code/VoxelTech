#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "VoxelHistorySubsystem.generated.h"

class UWorld;

/**
 * The items whose recipes or uses the player looked up last, newest first, like JEI's history. Kept on this
 * computer (GameUserSettings.ini), not on the server; written when the inventory closes or the game ends.
 */
UCLASS()
class VOXELTECH_API UVoxelHistorySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** The history of the world's game, or null without one. */
	static UVoxelHistorySubsystem* Of(const UWorld* World);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The remembered items, newest first. */
	const TArray<FString>& GetItems() const { return Items; }
	/** Puts the item first and forgets the oldest beyond MostItems. */
	void Remember(const FString& Item);
	/** Writes the list to GameUserSettings.ini if it changed since. */
	void Save();

	/** Fires after the list changed. */
	FSimpleMulticastDelegate OnChanged;

	static constexpr int32 MostItems = 50;

private:
	TArray<FString> Items;
	bool bUnsaved = false;
};
