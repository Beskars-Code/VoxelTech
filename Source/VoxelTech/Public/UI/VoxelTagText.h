#pragma once

#include "CoreMinimal.h"
#include "Gameplay/VoxelGameplayCore.h"

/** How screens write an item's or a block's tags: debug views list every tag by ID, players read only the named ones. */
namespace VoxelTagText
{
	/** Every tag as "#" and its ID: "#c:planks, #c:wood"; empty for none. */
	VOXELTECH_API FString Ids(const TArray<FVoxelTag>& Tags);
	/** The names of the named tags: "Planks, Wood"; empty when none is named (technical tags stay hidden). */
	VOXELTECH_API FString Names(const TArray<FVoxelTag>& Tags);
}
