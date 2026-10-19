#pragma once

#include "ModuleBindings/Types/DefinitionFileType.g.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"

#include "CoreMinimal.h"
#include "Horizon/VoxelHorizonCore.h"

/**
 * Built far tiles on disk, so a place seen once loads at once next time: Saved/HorizonCache/<world>/<level>/,
 * one file per tile and edits. The world folder's name hashes the code tiles are made by, the definitions, the
 * palette and the seed, so tiles of anything else are never read. Thread-safe.
 */
class FVoxelHorizonCache
{
public:
	FVoxelHorizonCache(const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed);

	/** The tile saved for these edits, if any. */
	TOptional<FVoxelHorizonTileMesh> Load(const FVoxelHorizonTileKey& Key, uint64 Edits) const;
	void Save(const FVoxelHorizonTileMesh& Mesh, uint64 Edits) const;
	/** Past the size limit, deletes files down to three quarters of it: those of other code, content or seeds first,
	 *  then the least recently read or written. */
	void Trim() const;

private:
	FString PathOf(const FVoxelHorizonTileKey& Key, uint64 Edits) const;

	FString Root;
	FString World;
};
