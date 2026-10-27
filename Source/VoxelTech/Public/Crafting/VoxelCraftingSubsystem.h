#pragma once

#include "CoreMinimal.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/CraftJobType.g.h"
#include "VoxelCraftingSubsystem.generated.h"

/**
 * The local player's crafting as the server holds it: their 3x3 crafting grid
 * (a container of kind CraftingGrid) and what it makes, their queue of crafts
 * (my_craft_job), the workbench they craft at while its screen is open, and
 * requests to fill, empty or craft the grid, or cancel. The server takes the
 * grid's items up front, times each craft and hands out what it makes. The match
 * and the queue are kept as their rows change, so screens read them every frame
 * for free. It also holds the machines' recipes, for the recipe browser.
 */
UCLASS()
class VOXELTECH_API UVoxelCraftingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** The queue, the craft being made first. */
	const TArray<FCraftJobType>& GetQueue() const { return Queue; }
	/** How many items a queued job still makes. */
	int32 ItemsLeft(const FCraftJobType& Job) const;
	/** How far the craft being made is, from 0 to 1; unset while nothing is being made. */
	TOptional<float> GetProgress() const;
	/** Seconds until the craft being made is done; unset while nothing is being made. */
	TOptional<float> GetSecondsLeft() const;
	/** Every recipe, in ID order, once the game's definitions arrived. */
	const TArray<FVoxelRecipe>& GetRecipes() const { return Recipes; }
	const FVoxelRecipe* FindRecipe(const FString& Id) const;
	/** Every machine recipe (a furnace's smelting), in ID order, once the game's definitions arrived. */
	const TArray<FVoxelMachineRecipe>& GetMachineRecipes() const { return MachineRecipes; }

	/** The workbench the player crafts at (its block_entity ID) while its screen is open; unset in the inventory. */
	TOptional<uint64> GetBench() const { return Bench; }
	/** The workbench screen sets it when it opens and unsets it when it closes; crafting and filling the grid send it. */
	void SetBench(TOptional<uint64> InBench) { Bench = InBench; }
	/** Whether a recipe crafts where the player is now: a hand recipe anywhere, a workbench recipe only at a workbench. */
	bool CraftsHere(const FVoxelRecipe& Recipe) const;

	/** What the player's crafting grid makes now: an index in GetRecipes(), or INDEX_NONE, and how many crafts it allows. */
	const FVoxelGridMatch& GetGridMatch() const { return GridMatch; }
	/**
	 * How many items FillGrid can use for a recipe's ingredient, given the items it takes (FVoxelGameplayCore::ItemsOf: the
	 * item, or all of a tag's items, which a cell may mix): what the player carries and what the grid holds (it goes back first).
	 */
	int32 CountForGrid(const TArray<FString>& Choices) const;
	/** Asks the server to craft what the grid makes: once, or with bAll as many times as the grid allows. */
	void CraftGrid(bool bAll);
	/**
	 * Asks the server to put a recipe's items in the grid from the backpack and belt: one set, or with bAll as many
	 * as the player carries. What was in the grid goes back first.
	 */
	void FillGrid(const FString& Recipe, bool bAll);
	/** Asks the server to put the grid's items back in the backpack and belt; what does not fit stays in the grid. */
	void EmptyGrid();
	void Cancel(uint64 Job);

	/** Fires after the queue changed: a job was added, made progress, finished or was cancelled. */
	FSimpleMulticastDelegate OnQueueChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	void LoadRecipes();
	/** Matches the grid again, after its stacks or the recipes changed. */
	void UpdateGridMatch();
	/** Reads the queue again, after its rows changed. */
	void ReadQueue();
	void HandleContainerChanged(uint64 Container);

	UFUNCTION()
	void HandleJobInsert(const FEventContext& Context, const FCraftJobType& NewRow);

	UFUNCTION()
	void HandleJobUpdate(const FEventContext& Context, const FCraftJobType& OldRow, const FCraftJobType& NewRow);

	UFUNCTION()
	void HandleJobDelete(const FEventContext& Context, const FCraftJobType& DeletedRow);

	UFUNCTION()
	void HandleCraftGrid(const FReducerEventContext& Context, bool bAll, uint64 InBench);

	UFUNCTION()
	void HandleFillGrid(const FReducerEventContext& Context, const FString& Recipe, bool bAll, uint64 InBench);

	UFUNCTION()
	void HandleEmptyGrid(const FReducerEventContext& Context);

	UFUNCTION()
	void HandleCancelCraft(const FReducerEventContext& Context, uint64 Job);

	TArray<FVoxelRecipe> Recipes;
	TArray<FVoxelMachineRecipe> MachineRecipes;
	TOptional<uint64> Bench;
	FVoxelGridMatch GridMatch;
	TArray<FCraftJobType> Queue;
	FDelegateHandle TablesReadyHandle;
	FDelegateHandle GameplayReadyHandle;
	FDelegateHandle ContainerChangedHandle;
};
