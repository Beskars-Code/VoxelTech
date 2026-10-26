#include "FarTops/VoxelLightFarTops.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "VoxelLightWorld.h"

using namespace VoxelLightLayout;

namespace
{
	/** Pages read per frame at most, nearest the camera first, and the time they may take (at least one is read): a new
	 *  world fills every map in a second or two while far terrain refines, without holding up a frame. */
	constexpr int32 PagesPerFrame = 32;
	constexpr double SecondsPerFrame = 0.001;
	const FIntPoint NoPage(MAX_int32);

	int32 FloorDivide(int32 Value, int32 Divisor)
	{
		return Value >= 0 ? Value / Divisor : -((-Value + Divisor - 1) / Divisor);
	}

	int32 CeilDivide(int32 Value, int32 Divisor)
	{
		return -FloorDivide(-Value, Divisor);
	}

	int32 TexelBlocks(int32 Level)
	{
		return FarFirstTexel << Level;
	}

	int32 PageBlocks(int32 Level)
	{
		return FarPage * TexelBlocks(Level);
	}

	int32 SlotIndex(const FIntPoint& Page)
	{
		return Wrap(Page.X, FarPages) + FarPages * Wrap(Page.Y, FarPages);
	}

	/** Which of the world pages sharing a slot a texel belongs to, so the shaders tell a page they were not handed yet
	 *  from the one they read (VoxelLightCommon.ush, FarTopAt). Never 0, which no page has. */
	uint32 PageTag(const FIntPoint& Page)
	{
		return 1u + (uint32(FloorDivide(Page.X, FarPages) & 0x7F) | uint32(FloorDivide(Page.Y, FarPages) & 0x7F) << 7);
	}

	/** One page as it is read: each texel's top, and the width of the cells it came from (finer ones win). */
	struct FPageTops
	{
		uint16 Tops[FarPageWords] = {};
		int32 CellBlocks[FarPageWords];

		FPageTops() { for (int32& Cell : CellBlocks) { Cell = MAX_int32; } }

		/** A cell's top in a texel: it replaces what coarser cells gave and takes the highest of equally fine ones. */
		void Put(int32 Texel, uint16 Top, int32 Cell)
		{
			if (Cell < CellBlocks[Texel]) { CellBlocks[Texel] = Cell; Tops[Texel] = Top; }
			else if (Cell == CellBlocks[Texel]) { Tops[Texel] = FMath::Max(Tops[Texel], Top); }
		}

		/** Writes a patch into the page, whose first texel is at MinBlock and whose texels are Texel blocks wide. */
		void Write(const FVoxelLightFarPatch& Patch, const FIntPoint& MinBlock, int32 Texel)
		{
			if (Patch.Cells <= 0 || Patch.Tops.Num() < Patch.Cells * Patch.Cells || Patch.CellBlocks <= 0) { return; }
			if (Patch.CellBlocks >= Texel) { WriteWideCells(Patch, MinBlock, Texel); }
			else { WriteNarrowCells(Patch, MinBlock, Texel); }
		}

	private:
		/** Each texel lies in one cell: walk the texels the patch covers. */
		void WriteWideCells(const FVoxelLightFarPatch& Patch, const FIntPoint& MinBlock, int32 Texel)
		{
			const int32 Cell = Patch.CellBlocks;
			const FIntPoint Low(FMath::Max(0, FloorDivide(Patch.MinBlock.X - MinBlock.X, Texel)), FMath::Max(0, FloorDivide(Patch.MinBlock.Y - MinBlock.Y, Texel)));
			const FIntPoint End = Patch.MinBlock + FIntPoint(Patch.Cells * Cell) - MinBlock;
			const FIntPoint High(FMath::Min(FarPage, CeilDivide(End.X, Texel)), FMath::Min(FarPage, CeilDivide(End.Y, Texel)));
			for (int32 Z = Low.Y; Z < High.Y; ++Z)
			{
				const int32 CellZ = FloorDivide(MinBlock.Y + Z * Texel - Patch.MinBlock.Y, Cell);
				if (CellZ < 0 || CellZ >= Patch.Cells) { continue; }
				for (int32 X = Low.X; X < High.X; ++X)
				{
					const int32 CellX = FloorDivide(MinBlock.X + X * Texel - Patch.MinBlock.X, Cell);
					if (CellX >= 0 && CellX < Patch.Cells) { Put(X + FarPage * Z, Patch.Tops[CellX + Patch.Cells * CellZ], Cell); }
				}
			}
		}

		/** Each cell lies in one texel: walk the cells inside the page, two along each side of a texel where more fit (a
		 *  coarse level, read far from the camera, needs no thin spire). */
		void WriteNarrowCells(const FVoxelLightFarPatch& Patch, const FIntPoint& MinBlock, int32 Texel)
		{
			const int32 Cell = Patch.CellBlocks;
			const int32 Stride = FMath::Max(1, Texel / Cell / 2);
			const FIntPoint Low(FMath::Max(0, FloorDivide(MinBlock.X - Patch.MinBlock.X, Cell)), FMath::Max(0, FloorDivide(MinBlock.Y - Patch.MinBlock.Y, Cell)));
			const FIntPoint End = MinBlock + FIntPoint(FarPage * Texel) - Patch.MinBlock;
			const FIntPoint High(FMath::Min(Patch.Cells, CeilDivide(End.X, Cell)), FMath::Min(Patch.Cells, CeilDivide(End.Y, Cell)));
			for (int32 Z = Low.Y; Z < High.Y; Z += Stride)
			{
				const int32 TexelZ = FloorDivide(Patch.MinBlock.Y + Z * Cell - MinBlock.Y, Texel);
				if (TexelZ < 0 || TexelZ >= FarPage) { continue; }
				for (int32 X = Low.X; X < High.X; X += Stride)
				{
					const int32 TexelX = FloorDivide(Patch.MinBlock.X + X * Cell - MinBlock.X, Texel);
					if (TexelX >= 0 && TexelX < FarPage) { Put(TexelX + FarPage * TexelZ, Patch.Tops[X + Patch.Cells * Z], Cell); }
				}
			}
		}
	};
}

FVoxelLightFarTops::FVoxelLightFarTops()
{
	Reset();
}

void FVoxelLightFarTops::Reset()
{
	bClearGpu = true;
	for (FLevel& Map : Levels)
	{
		Map.bValid = false;
		Map.Pages.Init(NoPage, FarPages * FarPages);
		Map.PageTops.Init(0, FarPages * FarPages);
		Map.Pending.Reset();
	}
}

void FVoxelLightFarTops::MarkChanged(const FIntRect& Blocks)
{
	if (Blocks.IsEmpty()) { return; }
	for (int32 Level = 0; Level < FarLevels; ++Level)
	{
		FLevel& Map = Levels[Level];
		if (!Map.bValid) { continue; }
		const int32 Side = PageBlocks(Level);
		const FIntPoint Low(FMath::Max(FloorDivide(Blocks.Min.X, Side), Map.PageMin.X), FMath::Max(FloorDivide(Blocks.Min.Y, Side), Map.PageMin.Y));
		const FIntPoint High(FMath::Min(FloorDivide(Blocks.Max.X - 1, Side), Map.PageMin.X + FarPages - 1),
			FMath::Min(FloorDivide(Blocks.Max.Y - 1, Side), Map.PageMin.Y + FarPages - 1));
		for (int32 Z = Low.Y; Z <= High.Y; ++Z)
		{
			for (int32 X = Low.X; X <= High.X; ++X) { Map.Pending.Add(FIntPoint(X, Z)); }
		}
	}
}

void FVoxelLightFarTops::Update(const FVector& CameraBlocks, const IVoxelLightSource& Source, FVoxelLightBatch& Batch)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLight_FarTops);
	Batch.bClearFarTops = bClearGpu;
	bClearGpu = false;
	struct FWaiting
	{
		double Priority;
		int32 Level;
		FIntPoint Page;
	};
	TArray<FWaiting> Waiting;
	for (int32 Level = 0; Level < FarLevels; ++Level)
	{
		Follow(Level, CameraBlocks);
		// Pages away from the camera, so every map fills from the camera out at the same pace.
		const double Side = PageBlocks(Level);
		const FVector2D Camera(CameraBlocks.X / Side - 0.5, CameraBlocks.Z / Side - 0.5);
		for (const FIntPoint& Page : Levels[Level].Pending)
		{
			Waiting.Add({FVector2D::DistSquared(Camera, FVector2D(Page)), Level, Page});
		}
	}
	if (Waiting.IsEmpty()) { return; }
	const int32 Count = FMath::Min(Waiting.Num(), PagesPerFrame);
	Waiting.Sort([](const FWaiting& A, const FWaiting& B) { return A.Priority < B.Priority; });
	const double Until = FPlatformTime::Seconds() + SecondsPerFrame;
	for (int32 Index = 0; Index < Count && (Index == 0 || FPlatformTime::Seconds() < Until); ++Index)
	{
		Levels[Waiting[Index].Level].Pending.Remove(Waiting[Index].Page);
		ReadPage(Waiting[Index].Level, Waiting[Index].Page, Source, Batch);
	}
}

void FVoxelLightFarTops::Describe(FVoxelLightFrame& Frame) const
{
	uint16 Highest = 0;
	for (int32 Level = 0; Level < FarLevels; ++Level)
	{
		Frame.FarPageMin[Level] = Levels[Level].PageMin;
		for (const uint16 Top : Levels[Level].PageTops) { Highest = FMath::Max(Highest, Top); }
	}
	Frame.FarMaxTop = Highest;
}

void FVoxelLightFarTops::Follow(int32 Level, const FVector& CameraBlocks)
{
	FLevel& Map = Levels[Level];
	const int32 Side = PageBlocks(Level);
	const FIntPoint Camera(FMath::FloorToInt32(CameraBlocks.X / Side), FMath::FloorToInt32(CameraBlocks.Z / Side));
	const FIntPoint Min = Camera - FIntPoint(FarPages / 2);
	if (Map.bValid && Min == Map.PageMin) { return; }
	Map.PageMin = Min;
	Map.bValid = true;
	for (int32 Z = 0; Z < FarPages; ++Z)
	{
		for (int32 X = 0; X < FarPages; ++X)
		{
			const FIntPoint Page = Min + FIntPoint(X, Z);
			FIntPoint& Held = Map.Pages[SlotIndex(Page)];
			if (Held == Page) { continue; }
			Held = Page;
			Map.PageTops[SlotIndex(Page)] = 0;
			Map.Pending.Add(Page);
		}
	}
	for (auto It = Map.Pending.CreateIterator(); It; ++It)
	{
		if (!InMap(Map, *It)) { It.RemoveCurrent(); }
	}
}

void FVoxelLightFarTops::ReadPage(int32 Level, const FIntPoint& Page, const IVoxelLightSource& Source, FVoxelLightBatch& Batch)
{
	const int32 Texel = TexelBlocks(Level);
	const FIntPoint MinBlock = Page * PageBlocks(Level);
	FPageTops Read;
	Source.ReadFarTops(FIntRect(MinBlock, MinBlock + FIntPoint(PageBlocks(Level))),
		[&Read, &MinBlock, Texel](const FVoxelLightFarPatch& Patch) { Read.Write(Patch, MinBlock, Texel); });
	const uint32 Tag = PageTag(Page) << 16;
	const int32 Data = Batch.FarData.Num() / FarPageWords;
	uint32* Words = &Batch.FarData[Batch.FarData.AddUninitialized(FarPageWords)];
	uint16 Highest = 0;
	for (int32 Index = 0; Index < FarPageWords; ++Index)
	{
		Words[Index] = Read.Tops[Index] | Tag;
		Highest = FMath::Max(Highest, Read.Tops[Index]);
	}
	Levels[Level].PageTops[SlotIndex(Page)] = Highest;
	const FIntPoint Slot(Wrap(Page.X, FarPages), Wrap(Page.Y, FarPages));
	Batch.FarPages.Add(FIntVector4(Slot.X * FarPage, Slot.Y * FarPage + Level * FarSide, 0, Data));
}

bool FVoxelLightFarTops::InMap(const FLevel& Map, const FIntPoint& Page) const
{
	const FIntPoint Relative = Page - Map.PageMin;
	return FMath::Min(Relative.X, Relative.Y) >= 0 && FMath::Max(Relative.X, Relative.Y) < FarPages;
}
