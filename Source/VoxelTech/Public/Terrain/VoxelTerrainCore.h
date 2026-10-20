#pragma once

#include "CoreMinimal.h"
#include "Liquids/VoxelFluid.h"
#include "ProceduralMeshComponent.h"
#include "ModuleBindings/Types/BlockPaletteType.g.h"
#include "ModuleBindings/Types/DefinitionFileType.g.h"
#include "ModuleBindings/Types/FacingType.g.h"

struct VtTerrain;
struct FVoxelLightBlock;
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
};

/** One block drawn on its own (a plant, or a block giving light): its palette number, block position (x east,
 *  y up, z south) and the way it faces (up unless it hangs on a wall, like a wall torch). */
struct FVoxelBlockSpot
{
	uint16 Number = 0;
	FIntVector Block;
	EFacingType Facing = EFacingType::Up;
	/** Whether its block takes one cell; a bigger one (a tall torch) is never turned at random. */
	bool bSingleCell = true;
};

/** A block that plays ambient effects (a torch's flame, leaves falling): its palette number, its block
 *  position (x east, y up, z south), whether the block below it is air, and the way it faces (its effects
 *  turn and move with it). */
struct FVoxelEffectSpot
{
	uint16 Number = 0;
	FIntVector Block;
	bool bAirBelow = false;
	EFacingType Facing = EFacingType::Up;
	float Height = 0.f;
	bool bWaterfall = false;
	float Influence = 0.f;
};

/** The light a block gives off, such as a torch's: Level (1 to 15) is how many blocks it reaches,
 *  Flicker how much its flame flickers (0 steady to 1; the light itself is steady). */
struct FVoxelBlockLight
{
	int32 Level = 0;
	FColor Color;
	float Flicker = 0.f;
};

/** How a block faces in its cell: a model is drawn facing north (or up), and a block facing a side turns to it. */
struct FVoxelFacing
{
	/** Whether Facing is one of the four sides, where a block that hangs on walls shows its wall model. */
	static bool IsSide(EFacingType Facing);

	/** The quarter turns from north (east is one) a plant is drawn turned by: to its facing on a side (a wall
	 *  torch), otherwise by a hash of where it stands so a meadow does not repeat, unless its block takes several
	 *  cells (bSingleCell false), whose cells must stay where its footprint says. Only Block's place in its chunk
	 *  column counts, so world and column-local positions give the same. */
	static int32 PlantTurns(uint16 Number, const FIntVector& Block, EFacingType Facing, bool bSingleCell);
};

/** Plants, lights and ambient effects belonging to one section or merged column. */
struct FVoxelSectionSpots
{
	TArray<FVoxelBlockSpot> Plants;
	TArray<FVoxelBlockSpot> Lights;
	/** Ambient effects alone never keep a section alive. */
	TArray<FVoxelEffectSpot> EffectSpots;
};

/**
 * A section's meshes: opaque blocks' flat faces (terrain material, with collision), see-through
 * blocks' flat faces (leaves, cut-out material), opaque blocks that give light (lamps: terrain
 * material, with collision), the shells above faces with raised details
 * (details material), liquid surfaces (liquid material, no collision), plants (instances) and the
 * spots of blocks giving light (only the look panel's light readout reads them now).
 * Face vertex colors carry the block's open sides in alpha, which flush neighbors blend in red, and
 * whether the face's texture turns a random quarter (random_rotation, top and bottom faces) in green.
 */
struct FVoxelSectionMeshes : FVoxelSectionSpots
{
	FVoxelSectionMesh Solid;
	FVoxelSectionMesh Cutout;
	FVoxelSectionMesh Lit;
	FVoxelSectionMesh Details;
	FVoxelSectionMesh Liquid;
	bool IsEmpty() const;
};

/** Native-precision attributes in Unreal axes; positions remain in blocks until column upload. */
struct FVoxelCachedSectionVertex
{
	FVector3f PositionBlocks;
	FVector3f Normal;
	FVector3f Tangent;
	FVector2f UV0;
	uint32 Tile;
	bool bFlipTangentY;
};

/** Compact retained section data; optional attribute arrays preserve the bridge's fallback behavior. */
struct FVoxelCachedSectionMesh
{
	TArray<FVoxelCachedSectionVertex> Vertices;
	TArray<int32> Triangles;
	TArray<FVector2f> UV2;
	TArray<FVector2f> UV3;
	TArray<FColor> Colors;

	void AppendTo(FVoxelSectionMesh& Mesh, const FVector& Offset) const;
	int64 Bytes() const;
};

/** The section cache and worker result; expanded only for a column's component uploads. */
struct FVoxelCachedSectionMeshes : FVoxelSectionSpots
{
	FVoxelCachedSectionMesh Solid;
	FVoxelCachedSectionMesh Cutout;
	FVoxelCachedSectionMesh Lit;
	FVoxelCachedSectionMesh Details;
	FVoxelCachedSectionMesh Liquid;

	bool IsEmpty() const;
	int64 Bytes() const;
	int64 VertexCount() const;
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

	/** Meshes one section from PaddedSide cubed palette numbers (x fastest, then z, then y). Facings holds the way each
	 *  padded block faces, in the same order; CellParts which
	 *  part of its block each holds, or nothing when every one is a block's first (only those draw, light and play). */
	FVoxelCachedSectionMeshes MeshSection(const TArray<uint16>& PaddedBlocks, const TArray<EFacingType>& Facings, const TArray<uint16>& CellParts) const;

	/** Whether a palette number is a liquid, such as water. */
	bool IsLiquid(uint16 Number) const;
	const struct FVoxelFluid* Fluid(uint16 Number) const;
	/** Mesher corner heights for a 3x2x3 neighborhood, x fastest, then z, then y. */
	void FluidHeights(const uint16* Cells, const FIntVector& Block, float* Out) const;

	/** Whether a palette number is a see-through terrain block (leaves), drawn cut out: light from the sky passes it. */
	bool IsSeeThrough(uint16 Number) const;

	/** The average color seen looking down on a palette number (sRGB), which maps draw it in; unset for air. */
	TOptional<FColor> TopColor(uint16 Number, EFacingType Facing = EFacingType::Up) const;

	/** Whether a palette number is a plant (drawn as its own model, not terrain faces). */
	bool IsPlant(uint16 Number) const { return PlantMeshes.Contains(Number); }

	/** Every plant's mesh by palette number, centered on its block's bottom face, in centimeters. */
	const TMap<uint16, FVoxelSectionMesh>& GetPlantMeshes() const { return PlantMeshes; }

	/** The meshes of plants that look different on a wall (a wall torch), placed like their plant meshes and drawn
	 *  hanging on a south wall, facing north. */
	const TMap<uint16, FVoxelSectionMesh>& GetWallMeshes() const { return WallMeshes; }

	/** Whether a ray from Origin (blocks from the block's lowest corner: x east, y up, z south) along Direction hits a
	 *  block of palette number Number facing Facing, drawn turned Turns quarter turns (FVoxelFacing::PlantTurns):
	 *  anywhere in its cube for a full block, only on one of its voxels for a plant. */
	bool AimHits(uint16 Number, EFacingType Facing, int32 Turns, const FVector& Origin, const FVector& Direction) const;

	/** The box around what AimHits can hit in such a block, in blocks from its lowest corner (x east, y up, z south). */
	FBox AimBox(uint16 Number, EFacingType Facing, int32 Turns) const;

	/** Where part Part of a block of palette number Number facing Facing is from its first part, the cell it was placed
	 *  in (blocks: x east, y up, z south); zero for a part it does not have. */
	FIntVector PartOffset(uint16 Number, EFacingType Facing, uint16 Part) const;

	/** How many cells a block of palette number Number takes: 1 for most blocks (and air), 2 for a tall torch. */
	uint16 Parts(uint16 Number) const;

	/** The light of every block that gives some, by palette number. */
	const TMap<uint16, FVoxelBlockLight>& GetLights() const { return Lights; }

	/** How every palette number takes part in the voxel lighting (Source/VoxelLightRendering), indexed by palette number. */
	TArray<FVoxelLightBlock> LightBlocks() const;

	/** The tile atlas as a texture with its full mip chain. Game thread only. */
	UTexture2D* CreateAtlasTexture() const;

	/** The details atlas (each face's whole details pattern: color, and height in alpha), laid out as DetailsLayout says. Game thread only. */
	UTexture2D* CreateDetailsTexture() const;

	/** How each voxel of the tile atlas takes light (roughness, specular, metallic in RGB, facets in alpha), laid out
	 *  like it with the same mips, as linear data. Game thread only. */
	UTexture2D* CreateSurfaceTexture() const;
	UTexture2D* CreateAppearanceTexture() const;

	/** How each detail takes light (roughness, specular, metallic in RGB, facets in alpha), laid out like the details
	 *  atlas, as linear data. Game thread only. */
	UTexture2D* CreateDetailsSurfaceTexture() const;

	/** The voxel atlas (every block's 31 height slices of colors) the terrain materials step rays through up close. Game thread only. */
	FVoxelDetailAtlas CreateDetailAtlas() const;

	FVoxelAtlasLayout AtlasLayout() const;

	FVoxelAtlasLayout DetailsLayout() const;

	/** Copies one Rust mesh (blocks) into Unreal's units and axes (centimeters). */
	static FVoxelSectionMesh ToUnrealMesh(const struct VtMesh& Raw);

private:
	friend class FVoxelHorizonCore;
	friend class FVoxelWorldGenerator;
	explicit FVoxelTerrainCore(VtTerrain* InTerrain) : Terrain(InTerrain) {}

	/** Reads what Create keeps of one palette entry: its plant and wall meshes, its light, whether it plays ambient effects. */
	void ReadBlock(uint16 Number);

	/** Keeps a palette entry's mesh in Meshes when it has one. */
	static void KeepMesh(uint16 Number, const struct VtMesh& Raw, TMap<uint16, FVoxelSectionMesh>& Meshes);


	/** A texture laid out as Atlas says, with its mips, from each mip level's pixels: colors (sRGB), or data read
	 *  as it is when not bColors. */
	static UTexture2D* CreateTileTexture(const TCHAR* Name, const struct VtAtlas& Atlas, TFunctionRef<const uint8*(uint32)> MipPixels,
		bool bColors = true);

	static FVoxelAtlasLayout ToLayout(const struct VtAtlas& Atlas);

	/** The plant blocks, the blocks giving light and the blocks playing ambient effects inside a padded section, with
	 *  the ways they face (Facings and CellParts as MeshSection takes them). A cell holding a later part of its block is
	 *  none of these: the block's first cell draws its whole model, gives its light and plays its effects. */
	void FindSpots(const TArray<uint16>& PaddedBlocks, const TArray<EFacingType>& Facings, const TArray<uint16>& CellParts, FVoxelSectionSpots& OutSpots) const;
	/** Whether the light of block Number at Block (section blocks), under Above, shines from there: always, but for a
	 * glowing fluid, only from its open surface and once per 3 by 3 patch (LitFluidPatches, filled as it goes). */
	bool ShinesFrom(uint16 Number, const FIntVector& Block, uint16 Above, TSet<FIntVector>& LitFluidPatches) const;
	/** bLit: whether the block's light, if it has one, shines from this spot. */
	void AddSpot(const FVoxelBlockSpot& Spot, bool bAirBelow, bool bLit, FVoxelSectionSpots& OutSpots) const;
	void AddFluidSpots(uint16 Number, const FIntVector& Block, int32 Padded, const TArray<uint16>& Blocks, FVoxelSectionSpots& Out) const;
	void AddFluidSurface(uint16 Number, const FIntVector& Block, int32 Padded, const TArray<uint16>& Blocks, FVoxelSectionSpots& Out) const;
	void AddFluidImpact(uint16 Number, const FVoxelFluid& Info, const FIntVector& Block, int32 Padded, const TArray<uint16>& Blocks, FVoxelSectionSpots& Out) const;
	TOptional<float> ImpactSurface(const FVoxelFluid& Info, int32 Padded, const TArray<uint16>& Blocks) const;
	bool IsOpenPool(const FVoxelFluid& Info, int32 Padded, const TArray<uint16>& Blocks) const;
	TOptional<float> ImpactHeight(const FVoxelFluid& Info, uint16 Below, float OpenSurface) const;
	static FVoxelCachedSectionMesh ToCachedMesh(const struct VtMesh& Raw);

	VtTerrain* Terrain;
	/** Filled once at creation, read-only afterwards, so worker threads may read them. */
	TMap<uint16, FVoxelSectionMesh> PlantMeshes;
	TMap<uint16, FVoxelSectionMesh> WallMeshes;
	TMap<uint16, FVoxelBlockLight> Lights;
	TSet<uint16> AmbientEffects;
	TMap<uint16, FVoxelFluid> Fluids;
};
