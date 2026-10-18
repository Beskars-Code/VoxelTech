#pragma once

#include "CoreMinimal.h"
#include "Gameplay/VoxelGameplayCore.h"

/**
 * An item lying in the world as a small 3D model: its icon, drawn small, with every opaque pixel pushed out one pixel
 * deep (like Minecraft's dropped items), in centimeters, standing on the origin and centered on the Z axis. Empty for
 * an item with nothing to draw.
 */
FVoxelPartMesh BuildWorldItemModel(const FVoxelGameplayCore& Core, const FString& Item);
