#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"

struct VtTerrain;
class UTexture2D;

/** One mesh in Unreal space (centimeters from the section's corner), ready for a procedural mesh section. */
struct FVoxelSectionMesh
{
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FProcMeshTangent> Tangents;
	/** Position across the face, 0 to 1. */
	TArray<FVector2D> UV0;
	/** X holds the face's tile in the atlas. */
	TArray<FVector2D> UV1;
	/** The tiles of the faces flush beside this one past its +u and -u edges (-1 for none). */
	TArray<FVector2D> UV2;
	/** The same past its +v and -v edges. */
	TArray<FVector2D> UV3;
	/** Each vertex's voxel color (sRGB bytes); used by plant meshes. */
	TArray<FColor> Colors;

	/** Adds another mesh's triangles, moved by Offset. */
	void Append(const FVoxelSectionMesh& Other, const FVector& Offset);
};

/** One block drawn on its own (a plant, or a block giving light): its palette number and block position, x east, y up, z south. */
struct FVoxelBlockSpot
{
	uint16 Number = 0;
	FIntVector Block;
};

/** A block that plays ambient effects (a torch's flame, leaves falling): its palette number, its block
 *  position (x east, y up, z south), and whether the block below it is air. */
struct FVoxelEffectSpot
{
	uint16 Number = 0;
	FIntVector Block;
	bool bAirBelow = false;
};

/** The light a block gives off, such as a torch's: Level (1 to 15) is how many blocks it reaches,
 *  Flicker how much it flickers like a flame (0 steady to 1). */
struct FVoxelBlockLight
{
	int32 Level = 0;
	FColor Color;
	float Flicker = 0.f;
};

/**
 * A section's meshes: opaque blocks' flat faces (terrain material, with collision), see-through
 * blocks' flat faces (leaves, cut-out material), opaque blocks that give light (lamps: terrain
 * material, with collision, casting no shadows so their own light gets out), the shells above faces with raised details
 * (details material), liquid surfaces (liquid material, no collision), plants (instances) and the
 * blocks giving light (each gets a point light).
 * Face vertex colors carry the block's open sides in alpha, which flush neighbors blend in red, and
 * whether the face's texture turns a random quarter (random_rotation, top and bottom faces) in green.
 */
struct FVoxelSectionMeshes
{
	FVoxelSectionMesh Solid;
	FVoxelSectionMesh Cutout;
	FVoxelSectionMesh Lit;
	FVoxelSectionMesh Details;
	FVoxelSectionMesh Liquid;
	TArray<FVoxelBlockSpot> Plants;
	TArray<FVoxelBlockSpot> Lights;
	/** Blocks playing ambient effects; they draw through the other meshes, so they never keep a section alive alone. */
	TArray<FVoxelEffectSpot> EffectSpots;

	bool IsEmpty() const
	{
		return Solid.Triangles.IsEmpty() && Cutout.Triangles.IsEmpty() && Lit.Triangles.IsEmpty() && Details.Triangles.IsEmpty()
			&& Liquid.Triangles.IsEmpty()
			&& Plants.IsEmpty() && Lights.IsEmpty();
	}
};

/** The voxel atlas as a texture, with what the terrain materials need to find a voxel in it. */
struct FVoxelDetailAtlas
{
	UTexture2D* Texture = nullptr;
	int32 SlicesPerRow = 0;
	FIntPoint Size = FIntPoint::ZeroValue;
};

/** How an atlas is laid out, for the terrain materials' parameters. */
struct FVoxelAtlasLayout
{
	int32 TilesPerRow = 0;
	int32 TileRows = 0;
	/** Texels across a tile's pattern, its side less the padding texel: 31 voxels for a face tile, a whole details pattern for a details tile. */
	int32 PatternTexels = 0;
	/** Share of a tile its pattern fills (all but the padding texel). */
	float TileFill = 0.f;
	/** Depth of the lowest relief height, as a share of a block side. */
	float ReliefDepth = 0.f;
};

/**
 * The Rust terrain library (crates/bridge): bakes every block from the server's
 * definitions and meshes sections, with the same code as blocktool and the server.
 * MeshSection is safe to call from worker threads.
 */
class VOXELTECH_API FVoxelTerrainCore
{
public:
	/** Blocks per section side plus a one-block border from each neighbor. */
	static constexpr int32 PaddedSide = 17;
	static constexpr int32 SectionBlocks = 15;
	static constexpr double BlockSize = 100.0;

	/** Returns null and sets OutError when a definition is broken. */
	static TSharedPtr<FVoxelTerrainCore, ESPMode::ThreadSafe> Create(
		const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, FString& OutError);

	~FVoxelTerrainCore();
	FVoxelTerrainCore(const FVoxelTerrainCore&) = delete;
	FVoxelTerrainCore& operator=(const FVoxelTerrainCore&) = delete;

	/** The ID of the world type players start in, such as "voxeltech:terra". */
	FString HomeWorldType() const;

	/** Meshes one section from PaddedSide cubed palette numbers (x fastest, then z, then y). */
	FVoxelSectionMeshes MeshSection(const TArray<uint16>& PaddedBlocks) const;

	/** Whether a palette number is a liquid, such as water. */
	bool IsLiquid(uint16 Number) const;

	/** Whether a palette number is a plant (drawn as its own model, not terrain faces). */
	bool IsPlant(uint16 Number) const { return PlantMeshes.Contains(Number); }

	/** Every plant's mesh by palette number, centered on its block's bottom face, in centimeters. */
	const TMap<uint16, FVoxelSectionMesh>& GetPlantMeshes() const { return PlantMeshes; }

	/** The light of every block that gives some, by palette number. */
	const TMap<uint16, FVoxelBlockLight>& GetLights() const { return Lights; }

	/** The tile atlas as a texture with its full mip chain. Game thread only. */
	UTexture2D* CreateAtlasTexture() const;

	/** The details atlas (each face's whole details pattern: color, and height in alpha), laid out as DetailsLayout says. Game thread only. */
	UTexture2D* CreateDetailsTexture() const;

	/** The voxel atlas (every block's 31 height slices of colors) the terrain materials step rays through up close. Game thread only. */
	FVoxelDetailAtlas CreateDetailAtlas() const;

	FVoxelAtlasLayout AtlasLayout() const;

	FVoxelAtlasLayout DetailsLayout() const;

	/** Copies one Rust mesh (blocks) into Unreal's units and axes (centimeters). */
	static FVoxelSectionMesh ToUnrealMesh(const struct VtMesh& Raw);

private:
	friend class FVoxelHorizonCore;
	explicit FVoxelTerrainCore(VtTerrain* InTerrain) : Terrain(InTerrain) {}

	/** Reads what Create keeps of one palette entry: its plant mesh, its light, whether it plays ambient effects. */
	void ReadBlock(uint16 Number);


	/** A texture laid out as Atlas says, with its mips, from each mip level's pixels. */
	static UTexture2D* CreateTileTexture(const TCHAR* Name, const struct VtAtlas& Atlas, TFunctionRef<const uint8*(uint32)> MipPixels);

	static FVoxelAtlasLayout ToLayout(const struct VtAtlas& Atlas);

	/** The plant blocks, the blocks giving light and the blocks playing ambient effects inside a padded section. */
	void FindSpots(const TArray<uint16>& PaddedBlocks, FVoxelSectionMeshes& OutMeshes) const;
	void AddSpot(uint16 Number, const FIntVector& Block, bool bAirBelow, FVoxelSectionMeshes& OutMeshes) const;

	VtTerrain* Terrain;
	/** Filled once at creation, read-only afterwards, so worker threads may read them. */
	TMap<uint16, FVoxelSectionMesh> PlantMeshes;
	TMap<uint16, FVoxelBlockLight> Lights;
	TSet<uint16> AmbientEffects;
};
