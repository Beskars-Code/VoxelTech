#include "Horizon/VoxelHorizonCore.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Terrain/VoxelTerrainCore.h"
#include "voxeltech_bridge.h"

static_assert(sizeof(VtHorizonQuad) == sizeof(FVoxelHorizonQuad), "far quads cross the bridge as they are");
static_assert(sizeof(VtHorizonSurface) == sizeof(FVoxelHorizonSurface), "far surfaces cross the bridge as they are");
static_assert(VT_HORIZON_BUCKETS == VoxelHorizonDraw::Buckets, "far quad buckets match the bridge's");

namespace
{
	bool PollCancelled(const void* Context)
	{
		return static_cast<const TAtomic<bool>*>(Context)->Load(EMemoryOrder::Relaxed);
	}

	struct FMetadataContext
	{
		TFunctionRef<bool(const FVoxelHorizonTileKey&, FVoxelHorizonTileMetadata&)> Metadata;
	};

	bool ReadHeights(const void* Context, uint8_t Level, int32_t X, int32_t Z, int32_t* Out)
	{
		FVoxelHorizonTileMetadata Metadata;
		if (!static_cast<const FMetadataContext*>(Context)->Metadata({X, Z, Level}, Metadata)) { return false; }
		Out[0] = Metadata.Heights.X;
		Out[1] = Metadata.Heights.Y;
		Out[2] = Metadata.DetailError;
		return true;
	}

	VtHorizonView ToRaw(const FVoxelHorizonViewpoint& View)
	{
		return {{View.Camera.X, View.Camera.Y, View.Camera.Z}, View.Range, View.Scale, View.PixelError, View.PlanetRadius, View.Flat};
	}

	VtHorizonEditedSection ToRaw(const FVoxelHorizonEditedSection& Section)
	{
		return {Section.Chunk.X, Section.Chunk.Y, Section.Level, Section.Blocks.GetData(),
			Section.Facings.IsEmpty() ? nullptr : Section.Facings.GetData(), Section.Parts.IsEmpty() ? nullptr : Section.Parts.GetData()};
	}

	FVoxelHorizonNodeMesh CopyNode(const VtHorizonNode& Source)
	{
		FVoxelHorizonNodeMesh Node;
		Node.Node = Source.node;
		Node.Low = Source.low;
		Node.High = Source.high;
		FMemory::Memcpy(Node.Counts, Source.counts, sizeof(Node.Counts));
		Node.Quads.SetNumUninitialized(static_cast<int32>(Source.quad_count));
		FMemory::Memcpy(Node.Quads.GetData(), Source.quads, Source.quad_count * sizeof(FVoxelHorizonQuad));
		Node.Surfaces.SetNumUninitialized(static_cast<int32>(Source.surface_count));
		if (Source.surface_count > 0)
		{
			FMemory::Memcpy(Node.Surfaces.GetData(), Source.surfaces, Source.surface_count * sizeof(FVoxelHorizonSurface));
		}
		return Node;
	}
}

FIntPoint FVoxelHorizonTileMesh::Heights() const
{
	if (Nodes.IsEmpty()) { return FIntPoint::ZeroValue; }
	FIntPoint Span(MAX_int32, MIN_int32);
	for (const FVoxelHorizonNodeMesh& Node : Nodes)
	{
		Span.X = FMath::Min(Span.X, Node.Low);
		Span.Y = FMath::Max(Span.Y, Node.High);
	}
	return Span;
}

int64 FVoxelHorizonTileMesh::Slots() const
{
	int64 Total = 0;
	for (const FVoxelHorizonNodeMesh& Node : Nodes) { Total += VoxelHorizonDraw::HeaderQuads + Node.Quads.Num(); }
	return Total;
}

TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> FVoxelHorizonCore::Create(const FVoxelTerrainCore& Surface, uint64 Seed, FString& Error)
{
	char* RawError = nullptr;
	VtHorizon* Horizon = vt_horizon_new(Surface.Terrain, Seed, &RawError);
	if (!Horizon)
	{
		Error = UTF8_TO_TCHAR(RawError);
		vt_free_error(RawError);
		return nullptr;
	}
	const VtHorizonInfo Info = vt_horizon_info(Horizon);
	return MakeShareable(new FVoxelHorizonCore(Horizon, Info.half_size, Info.height, Info.sea_level));
}

FVoxelHorizonCore::FVoxelHorizonCore(VtHorizon* InHorizon, int32 InHalfSize, int32 InHeight, int32 InSeaLevel)
	: Horizon(InHorizon), WorldHalfSize(InHalfSize), WorldHeight(InHeight), WorldSeaLevel(InSeaLevel) {}

FVoxelHorizonCore::~FVoxelHorizonCore()
{
	vt_horizon_free(Horizon);
}

TOptional<FVoxelHorizonTileMesh> FVoxelHorizonCore::Build(const FVoxelHorizonTileKey& Key,
	TConstArrayView<FVoxelHorizonEditedSectionRef> Sections, uint32 Samples, uint32 SurfaceSamples, const TAtomic<bool>& Cancelled) const
{
	TArray<VtHorizonEditedSection> RawSections;
	RawSections.Reserve(Sections.Num());
	for (const FVoxelHorizonEditedSectionRef& Section : Sections)
	{
		RawSections.Add(ToRaw(*Section));
	}
	VtHorizonTile Raw;
	if (!vt_horizon_build(Horizon, Key.Level, Key.X, Key.Z, RawSections.GetData(), RawSections.Num(), Samples, SurfaceSamples, &PollCancelled, &Cancelled, &Raw))
	{
		return {};
	}
	FVoxelHorizonTileMesh Mesh;
	Mesh.Key = Key;
	Mesh.DetailError = Raw.detail_error;
	Mesh.Nodes.Reserve(static_cast<int32>(Raw.node_count));
	for (size_t Index = 0; Index < Raw.node_count; ++Index)
	{
		Mesh.Nodes.Add(CopyNode(Raw.nodes[Index]));
	}
	vt_horizon_free_tile(Raw);
	return Mesh;
}

TArray<FVoxelHorizonWanted> FVoxelHorizonCore::Select(const FVoxelHorizonViewpoint& View,
	TFunctionRef<bool(const FVoxelHorizonTileKey&, FVoxelHorizonTileMetadata&)> Metadata) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonCore_Select);
	const VtHorizonView Raw = ToRaw(View);
	FMetadataContext Context{Metadata};
	const VtHorizonSelection Selection = vt_horizon_select(Horizon, &Raw, &ReadHeights, &Context);
	TArray<FVoxelHorizonWanted> Wanted;
	Wanted.Reserve(static_cast<int32>(Selection.count));
	for (size_t Index = 0; Index < Selection.count; ++Index)
	{
		const VtHorizonWanted& Tile = Selection.tiles[Index];
		Wanted.Add({{Tile.x, Tile.z, Tile.level}, Tile.split != 0});
	}
	vt_horizon_free_selection(Selection);
	return Wanted;
}

double FVoxelHorizonCore::Reach(const FVoxelHorizonViewpoint& View) const
{
	const VtHorizonView Raw = ToRaw(View);
	return vt_horizon_reach(Horizon, &Raw);
}
