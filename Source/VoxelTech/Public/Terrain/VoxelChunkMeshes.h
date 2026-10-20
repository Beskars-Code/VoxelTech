#pragma once

#include "Terrain/VoxelTerrainCore.h"

/** Main surfaces of a vertical section group, kept together for collision and culling bounds. */
struct FVoxelChunkMeshBand
{
	FVoxelSectionMesh Solid;
	FVoxelSectionMesh Cutout;
	FVoxelSectionMesh Liquid;

	bool IsEmpty() const
	{
		return Solid.Triangles.IsEmpty() && Cutout.Triangles.IsEmpty() && Liquid.Triangles.IsEmpty();
	}
};

/** One column's uploads: main surfaces in vertical bands, with the non-shadowing meshes and spots merged. */
struct FVoxelChunkMeshes : FVoxelSectionSpots
{
	TArray<FVoxelChunkMeshBand> Bands;
	FVoxelSectionMesh Details;
	FVoxelSectionMesh Lit;

	bool IsEmpty() const
	{
		if (!Plants.IsEmpty() || !Lights.IsEmpty()) { return false; }
		if (!Details.Triangles.IsEmpty() || !Lit.Triangles.IsEmpty()) { return false; }
		return !Bands.ContainsByPredicate([](const FVoxelChunkMeshBand& Band) { return !Band.IsEmpty(); });
	}
};
