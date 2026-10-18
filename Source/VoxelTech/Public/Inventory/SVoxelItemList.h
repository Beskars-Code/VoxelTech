#pragma once

#include "CoreMinimal.h"
#include "UI/Widgets/Items/SVoxelItemEntry.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class STextBlock;
class SUniformGridPanel;
class UVoxelItemsSubsystem;
class UWorld;
class FVoxelGameplayCore;

/** What the item list shows: JEI's tabs. */
enum class EVoxelListSource : uint8
{
	/** Every item and block in the game. */
	All,
	/** The player's bookmarks: items, and recipes shown by what they make with a star. */
	Bookmarks,
	/** The items whose recipes or uses the player opened last, newest first. */
	History,
};

/**
 * A list of items like JEI's: a search box (words match the name; @blocks and @items keep one kind; #planks
 * keeps the items of the item tags whose ID contains "planks"), as
 * many rows of entries as its height allows, and pages. What a click does is up to the screen: take a stack
 * in creative, show recipes in survival.
 */
class VOXELTECH_API SVoxelItemList : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelItemList) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
		SLATE_EVENT(FOnVoxelItemPicked, OnClicked)
		/** A bookmarked recipe was clicked: the recipe's ID. */
		SLATE_EVENT(FOnVoxelItemPicked, OnRecipeClicked)
		SLATE_EVENT(FOnVoxelItemPicked, OnHovered)
		SLATE_EVENT(FSimpleDelegate, OnUnhovered)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	EVoxelListSource GetSource() const { return Source; }
	void SetSource(EVoxelListSource NewSource);

private:
	enum class EKind : uint8 { Blocks, Items };

	/** One entry: an item, or a bookmarked recipe shown by what it makes. */
	struct FEntry
	{
		FString Item;
		/** Set for a bookmarked recipe. */
		FString Recipe;
		int32 Count = 0;
	};

	TSharedRef<SWidget> MakePager();
	TSharedRef<SWidget> MakeEntry(const FEntry& Entry) const;
	void Search(const FString& Text);
	/** The items of every item tag whose ID contains Part, such as all planks for "planks" or all ores for "c:ores". */
	TSet<FString> ItemsTagged(const FString& Part) const;
	void Turn(int32 By);
	void Fill();
	/** Fills the list again when the source that changed (the bookmarks or the history) is the one shown. */
	void Refresh(EVoxelListSource Changed);
	/** The source's entries that match the search. */
	TArray<FEntry> Matching() const;
	TArray<FEntry> Listed(const FVoxelGameplayCore& Core) const;
	TArray<FEntry> Bookmarked() const;
	TArray<FEntry> Remembered() const;
	static TArray<FEntry> EntriesOf(const TArray<FString>& Ids);
	bool Matches(const FVoxelGameplayCore& Core, const FString& Id) const;
	/** The rows of entries that fit the list's height now. */
	int32 FittingRows() const;
	/** Said where there is nothing to list: why, or how to fill it. */
	FText EmptyText() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	FOnVoxelItemPicked OnClicked;
	FOnVoxelItemPicked OnRecipeClicked;
	FOnVoxelItemPicked OnHovered;
	FSimpleDelegate OnUnhovered;
	TSharedPtr<SBox> GridArea;
	TSharedPtr<SUniformGridPanel> Grid;
	TSharedPtr<STextBlock> Empty;
	EVoxelListSource Source = EVoxelListSource::All;
	/** The search's words without the @kind and #tag ones. */
	TArray<FString> Words;
	/** For each #tag word, the items it matches: those of every item tag whose ID contains the rest of the word. */
	TArray<TSet<FString>> Tagged;
	/** The kind the search text asked for with @. */
	TOptional<EKind> SearchedKind;
	int32 Rows = 1;
	int32 Page = 0;
	/** Pages of the last search. */
	int32 Pages = 1;
};
