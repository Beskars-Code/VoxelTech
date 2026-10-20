#include "Terrain/Generation/VoxelWorldGenerator.h"

#include "Terrain/VoxelTerrainCore.h"
#include "voxeltech_bridge.h"

namespace
{
	constexpr int32 Side = FVoxelTerrainCore::SectionBlocks;
	constexpr int32 Blocks = Side * Side * Side;

	void TakeBlock(FVoxelColumnSurface& Out, const FVoxelTerrainCore& Core, uint16 Block, int32 Height)
	{
		if (Block == 0 || Core.IsPlant(Block)) { return; }
		if (Core.IsLiquid(Block))
		{
			if (Out.LiquidHeight == 0) { Out.LiquidHeight = Height; Out.Liquid = Block; }
			return;
		}
		if (Out.SolidHeight == 0) { Out.SolidHeight = Height; Out.Solid = Block; }
		if (!Core.IsSeeThrough(Block)) { Out.GroundHeight = Height; }
	}

	FVoxelColumnSurface ReadSurface(const FVoxelGeneratedColumn& Column, const FVoxelTerrainCore& Core, int32 Index)
	{
		FVoxelColumnSurface Out;
		// Down from the top until the ground: the top solid block (leaves too) is met on the way.
		for (int32 Section = Column.Sections.Num() - 1; Section >= 0 && Out.GroundHeight == 0; --Section)
		{
			const auto& Source = Column.Sections[Section];
			for (int32 Y = Side - 1; Y >= 0 && Out.GroundHeight == 0; --Y)
			{
				TakeBlock(Out, Core, Source.Blocks[Index + Side * Side * Y], Source.Level * Side + Y + 1);
			}
		}
		return Out;
	}
}

TSharedPtr<FVoxelWorldGenerator, ESPMode::ThreadSafe> FVoxelWorldGenerator::Create(
	TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> Surface, uint64 Seed, FString& Error)
{
	char* RawError = nullptr;
	VtWorldGenerator* Generator = vt_world_generator_new(Surface->Terrain, Seed, &RawError);
	if (!Generator)
	{
		Error = UTF8_TO_TCHAR(RawError);
		vt_free_error(RawError);
		return nullptr;
	}
	const VtWorldGeneratorInfo Info = vt_world_generator_info(Generator);
	return MakeShareable(new FVoxelWorldGenerator(Generator, MoveTemp(Surface), Info.half_size, Info.height));
}

FVoxelWorldGenerator::FVoxelWorldGenerator(VtWorldGenerator* InGenerator,
	TSharedPtr<const FVoxelTerrainCore, ESPMode::ThreadSafe> InSurface, int32 HalfSize, int32 Height)
	: Generator(InGenerator), Surface(MoveTemp(InSurface)), WorldHalfSize(HalfSize), WorldHeight(Height) {}

FVoxelWorldGenerator::~FVoxelWorldGenerator()
{
	vt_world_generator_free(Generator);
}

TOptional<FVoxelGeneratedColumn> FVoxelWorldGenerator::GenerateColumn(const FIntPoint& Position) const
{
	VtGeneratedColumn Raw{};
	if (!vt_world_generate_column(Generator, Position.X, Position.Y, &Raw)) { return {}; }
	FVoxelGeneratedColumn Column;
	Column.Column = Position;
	Column.Sections.Reserve(static_cast<int32>(Raw.section_count));
	for (size_t Index = 0; Index < Raw.section_count; ++Index)
	{
		const VtGeneratedSection& From = Raw.sections[Index];
		auto& Section = Column.Sections.AddDefaulted_GetRef();
		Section.Level = From.level;
		Section.Blocks.Append(From.blocks, Blocks);
		if (From.part_count == 0) { continue; }
		Section.Parts.SetNumZeroed(Blocks);
		for (size_t Part = 0; Part < From.part_count; ++Part) { Section.Parts[From.parts[Part].cell] = From.parts[Part].part; }
	}
	vt_generated_column_free(Raw);
	Column.Surfaces.Reserve(Side * Side);
	for (int32 Index = 0; Index < Side * Side; ++Index) { Column.Surfaces.Add(ReadSurface(Column, *Surface, Index)); }
	return Column;
}
