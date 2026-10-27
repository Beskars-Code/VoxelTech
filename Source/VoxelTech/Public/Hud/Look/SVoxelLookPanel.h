#pragma once

#include "CoreMinimal.h"
#include "Hud/Look/VoxelLookMode.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelBuildingComponent;

/**
 * The look-at panel at the HUD's top middle (after Jade): on glass, the picture of what the crosshair is on (a block,
 * a creature, or a pile of items lying nearer than the block) at the left, its title and lines beside it, as the mode
 * voxel.Hud.LookInfo names describes it (debug, friendly, or off for none). Hidden while the crosshair is on nothing. Each frame reads the target; the mode describes it again only when
 * the target or the mode changed, or after the mode's RefreshSeconds (debug: its light and edited mark change while
 * the aim stays).
 */
class VOXELTECH_API SVoxelLookPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelLookPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		/** Its aim is the block the crosshair is on. */
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelBuildingComponent>, Building)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	/** What the crosshair is on now; unset for nothing. */
	TOptional<FVoxelLookTarget> ReadTarget() const;
	/** The block the crosshair is on; unset for none. */
	TOptional<FVoxelLookTarget> ReadBlock() const;
	/** The pile of items the view aims at with its row's count, unset once the row is gone (picked up). */
	TOptional<FVoxelLookPile> ReadPile() const;
	/** The world_item row of the pile the view aims at, nearer than the block aimed at (or within reach when there is none). */
	TOptional<uint64> AimedPile() const;
	/** Takes the mode voxel.Hud.LookInfo names when the name changed; true when it did. */
	bool ReadMode();
	/** Whether the mode's lines about the target may have changed since they were read (Now: Slate seconds). */
	bool IsStale(double Now) const;
	/** Asks the mode to describe the target, and shows its answer. */
	void Describe();

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelBuildingComponent> Building;
	/** One mode per voxel.Hud.LookInfo name; a new mode registers here. A name without one (off) shows nothing. */
	TMap<FString, TUniquePtr<IVoxelLookMode>> Modes;
	/** The name Mode was taken for, and the mode; null for off. */
	FString ModeName;
	const IVoxelLookMode* Mode = nullptr;
	/** What the panel describes, and what the mode said about it. */
	TOptional<FVoxelLookTarget> Target;
	/** When the mode last described it, in Slate seconds. */
	double DescribedAt = 0.0;
	FVoxelLookInfo Info;
	/** Info's lines, one per row. */
	FText Lines;
	FSlateBrush Picture;
};
