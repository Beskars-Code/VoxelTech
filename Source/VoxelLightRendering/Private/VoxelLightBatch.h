#pragma once

#include "CoreMinimal.h"
#include "VoxelLightWorld.h"

/** The sizes the game thread and the GPU agree on; the shaders get them as defines (VoxelLightScene.cpp). */
namespace VoxelLightLayout
{
	constexpr int32 SectionSide = 15;
	constexpr int32 SectionCells = SectionSide * SectionSide * SectionSide;
	/** Sections along each side of the block window around the camera, and the window's side in blocks. */
	constexpr int32 WindowSections = 17;
	constexpr int32 WindowBlocks = WindowSections * SectionSide;
	constexpr int32 WindowSlots = WindowSections * WindowSections * WindowSections;
	/** Chunk columns along each side of the tops window, and its side in blocks. */
	constexpr int32 HeightColumns = 68;
	constexpr int32 HeightBlocks = HeightColumns * SectionSide;
	/** 32-bit words holding one section's palette numbers (two per word), one column's tops (one per block column:
	 *  FVoxelLightTops), one block's entry. */
	constexpr int32 SectionWords = (SectionCells + 1) / 2;
	constexpr int32 ColumnWords = SectionSide * SectionSide;
	constexpr int32 BlockWords = sizeof(FVoxelLightBlock) / sizeof(uint32);
	/** Light levels hold from the camera out to SpreadFadeStart blocks (along any axis) and fade to the far fallback
	 *  (straight-down sky, moderate under leaves) by SpreadFadeEnd: the camera is always at least that far from the
	 *  window's faces, so the fade moves smoothly with it instead of jumping a section at a time. */
	constexpr int32 SpreadFadeEnd = WindowSections / 2 * SectionSide;
	constexpr int32 SpreadFadeStart = SpreadFadeEnd - SectionSide;
	/** Casters are binned into a camera-centered grid of 24 by 24 by 24 cells of 4 blocks (96 blocks wide), at most 32
	 *  parts a cell; each caster is 7 vectors (VoxelLightCasters.usf). */
	constexpr int32 CasterCellBlocks = 4;
	constexpr int32 CasterGridCells = 24;
	constexpr int32 CasterCellCapacity = 32;
	constexpr int32 CasterVectors = 7;
	/** The far tops: the tops of far land (far terrain's drawn tiles) past the tops window, in FarLevels wrapped maps of
	 *  FarSide by FarSide texels around the camera, a texel FarFirstTexel blocks wide at level 0 and twice as wide at each
	 *  level above, so level L reaches FarSide / 2 * FarFirstTexel << L blocks out (1 km at level 0, 16 km at level 4).
	 *  They are read and written a page of FarPage by FarPage texels at a time; the levels are stacked in one texture. */
	constexpr int32 FarLevels = 5;
	constexpr int32 FarSide = 512;
	constexpr int32 FarPage = 32;
	constexpr int32 FarPages = FarSide / FarPage;
	constexpr int32 FarFirstTexel = 4;
	constexpr int32 FarPageWords = FarPage * FarPage;

	inline int32 Wrap(int32 Value, int32 Size) { const int32 Mod = Value % Size; return Mod < 0 ? Mod + Size : Mod; }
	inline FIntVector Wrap(const FIntVector& Value, int32 Size) { return FIntVector(Wrap(Value.X, Size), Wrap(Value.Y, Size), Wrap(Value.Z, Size)); }
}

/** What changed since the last frame, for the GPU: written on the game thread, applied once on the render thread. */
struct FVoxelLightBatch
{
	/** The palette table, when it changed (BlockWords words per palette number). */
	TOptional<TArray<uint32>> Blocks;
	/** Section slots to write: the slot's first texel (x, y, z) and the index of its data in SectionData, or -1 for air. */
	TArray<FIntVector4> Sections;
	TArray<uint32> SectionData;
	/** Tops slots to write: the slot's first texel (x, z, unused) and its data index in ColumnData, or -1 for none. */
	TArray<FIntVector4> Columns;
	TArray<uint32> ColumnData;
	/** Far tops pages to write: the page's first texel in the far tops texture (x, y with the level's rows, unused) and
	 *  the index of its FarPageWords words in FarData (each a texel's top, low 16 bits, and its page's tag, VoxelLightCommon.ush). */
	TArray<FIntVector4> FarPages;
	TArray<uint32> FarData;
	/** The far tops start over (a new map): every page is cleared before FarPages are written, so none of the old map's
	 *  stays valid where its tag would still match. */
	bool bClearFarTops = false;
	/** Slots (by index, x + 17 * (y + 17 * z)) whose blocks or tops changed: their light starts over from their own
	 *  (no light from around) at once, so their neighbors never read light that belonged elsewhere. */
	TArray<uint32> ResetSlots;
	/** Slots whose light is worked out again this frame (own light, then 15 spreading passes): each changed slot with
	 *  the 26 around it, a few hundred slots at most, nearest the camera first. */
	TArray<uint32> DirtySlots;

	bool HasWork() const
	{
		return Blocks.IsSet() || !Sections.IsEmpty() || !Columns.IsEmpty() || !FarPages.IsEmpty() || bClearFarTops || !ResetSlots.IsEmpty() ||
			!DirtySlots.IsEmpty();
	}
};

/** Where the windows stand and the sky's light, as of the latest frame. */
struct FVoxelLightFrame
{
	/** The block window's lowest corner (world blocks) and the tops window's (world x, z). */
	FIntVector WindowMinBlock = FIntVector::ZeroValue;
	FIntPoint HeightMinBlock = FIntPoint::ZeroValue;
	/** The highest sky top in the tops window: a shadow ray above it has nothing left to hit. */
	int32 MaxTop = 0;
	/** Each far tops level's lowest page (world pages of FarPage texels), and the highest far top of all. */
	FIntPoint FarPageMin[VoxelLightLayout::FarLevels] = {};
	int32 FarMaxTop = 0;
	/** The planet far terrain is drawn bent around, in blocks: its radius (0 for flat) and how far it stays flat. */
	FVector2f Planet = FVector2f::ZeroVector;
	FVoxelLightParams Params;
	/** The shadow casters (CasterVectors each), the caster grid's lowest corner (blocks from the block window's corner)
	 *  and the highest point of any caster there (a shadow ray above it has no caster left to meet). */
	TArray<FVector4f> Casters;
	FIntVector CasterGridMin = FIntVector::ZeroValue;
	float CasterTop = 0.f;
};
