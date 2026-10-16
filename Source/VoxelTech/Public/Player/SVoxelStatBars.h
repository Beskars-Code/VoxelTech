#pragma once

#include "CoreMinimal.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "UI/Widgets/VoxelIconBrush.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelStatsSubsystem;
class UWorld;

/**
 * The player's stats as bars, one per stat in the player file's order: a bar in the stat's color filling to
 * value / max over a sunk track, with the stat's pixel icon inside at its left end and "75/100" small in the
 * middle. A bar's tooltip names its stat; a bar stays hidden until the server sent its value. Bars change only
 * when their stat does. Made before the server's definitions arrived (the HUD), the bars appear once they do.
 */
class VOXELTECH_API SVoxelStatBars : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelStatBars) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	struct FRow
	{
		FVoxelStatInfo Info;
		/** Unset until the server sent it. */
		TOptional<float> Value;
		FText Text;
		FVoxelIconBrush Icon;
	};

	/** Makes one bar per stat and starts following their values; once, when the server's definitions are in. */
	void Build();
	/** The player's stats in file order; none before the server's definitions arrived. */
	TArray<FVoxelStatInfo> ReadStats() const;
	UVoxelStatsSubsystem* StatsSubsystem() const;
	TSharedRef<SWidget> MakeRow(int32 Index);
	/** Reads a stat's new value into its row. */
	void Update(const FString& Stat);

	TWeakObjectPtr<UWorld> World;
	/** One per stat, made once: the rows' widgets point into it. */
	TArray<FRow> Rows;
};
