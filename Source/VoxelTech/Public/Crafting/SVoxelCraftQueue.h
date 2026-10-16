#pragma once

#include "CoreMinimal.h"
#include "UI/Widgets/VoxelItemIconBrush.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelCraftingSubsystem;
class UVoxelItemsSubsystem;
class UWorld;
struct FVoxelRecipe;

/**
 * The HUD's strip for the craft being made, like Rust's: on its own glass, the made item's icon, "Torch x4 ·
 * 0.4 s · 2 queued", a progress bar, and a button to cancel it (the server refunds what was not made). Hidden
 * with nothing queued.
 */
class VOXELTECH_API SVoxelCraftQueue : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelCraftQueue) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	UVoxelCraftingSubsystem* Crafting() const;
	/** The recipe of the craft being made, or null. */
	const FVoxelRecipe* MadeRecipe() const;
	FString MadeItem() const;
	/** What is being made, such as "Torch x4 · 0.4 s · 2 queued"; empty with nothing queued. */
	FText Line() const;
	float Done() const;
	void CancelFirst() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	FVoxelItemIconBrush Icon;
};
