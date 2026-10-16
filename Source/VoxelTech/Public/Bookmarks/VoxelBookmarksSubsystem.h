#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/BookmarkType.g.h"
#include "VoxelBookmarksSubsystem.generated.h"

/**
 * The items and recipes the local player bookmarked, as the server keeps them
 * (my_bookmark), so they follow the player to any computer. Toggling asks the
 * server; the list here follows its rows.
 */
UCLASS()
class VOXELTECH_API UVoxelBookmarksSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** The bookmarks, oldest first. */
	const TArray<FBookmarkType>& GetBookmarks() const { return Bookmarks; }
	bool Has(EBookmarkKindType Kind, const FString& Target) const;
	/** Bookmarks the item or recipe, or takes its bookmark away. */
	void Toggle(EBookmarkKindType Kind, const FString& Target);

	/** Fires after the bookmarks changed. */
	FSimpleMulticastDelegate OnChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	/** Reads the bookmarks again, after their rows changed. */
	void ReadBookmarks();

	UFUNCTION()
	void HandleRowInsert(const FEventContext& Context, const FBookmarkType& NewRow);

	UFUNCTION()
	void HandleRowUpdate(const FEventContext& Context, const FBookmarkType& OldRow, const FBookmarkType& NewRow);

	UFUNCTION()
	void HandleRowDelete(const FEventContext& Context, const FBookmarkType& DeletedRow);

	UFUNCTION()
	void HandleAdd(const FReducerEventContext& Context, const EBookmarkKindType& Kind, const FString& Target);

	UFUNCTION()
	void HandleRemove(const FReducerEventContext& Context, const EBookmarkKindType& Kind, const FString& Target);

	TArray<FBookmarkType> Bookmarks;
	FDelegateHandle TablesReadyHandle;
};
