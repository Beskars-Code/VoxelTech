#include "Horizon/VoxelHorizonCore.h"

#include "Bridge/VoxelBridgeConversions.h"
#include "Horizon/Cache/VoxelHorizonCache.h"
#include "Terrain/VoxelTerrainCore.h"
#include "HAL/IConsoleManager.h"

int64 FVoxelHorizonMesh::Bytes() const
{
	return Vertices.GetAllocatedSize() + Triangles.GetAllocatedSize();
}

TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> FVoxelHorizonCore::Create(
	const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette,
	const FVoxelTerrainCore& Surface, uint64 Seed, FString& Error)
{
	FVoxelBridgeStrings Strings;
	TArray<VtDefinitionFile> RawFiles;
	TArray<VtPaletteEntry> RawPalette;
	for (const auto& File : Files) { RawFiles.Add({Strings.Add(File.Path), Strings.Add(File.Text)}); }
	for (const auto& Entry : Palette) { RawPalette.Add({Entry.Number, Strings.Add(Entry.Variant)}); }
	char* RawError = nullptr;
	VtHorizon* Horizon = vt_horizon_new(Surface.Terrain, RawFiles.GetData(), RawFiles.Num(), RawPalette.GetData(), RawPalette.Num(), Seed, &RawError);
	if (!Horizon)
	{
		Error = UTF8_TO_TCHAR(RawError);
		vt_free_error(RawError);
		return nullptr;
	}
	const VtHorizonInfo Info = vt_horizon_info(Horizon);
	return MakeShareable(new FVoxelHorizonCore(Horizon, Info.half_size, Info.height, MakeUnique<FVoxelHorizonCache>(Files, Palette, Seed)));
}

FVoxelHorizonCore::FVoxelHorizonCore(VtHorizon* InHorizon, int32 InHalfSize, int32 InHeight, TUniquePtr<FVoxelHorizonCache> InCache)
	: Horizon(InHorizon), Cache(MoveTemp(InCache)), WorldHalfSize(InHalfSize), WorldHeight(InHeight) {}

FString FVoxelHorizonCore::CacheStats() const { return Cache->Stats(); }

void FVoxelHorizonCore::DiscardCache() { Cache->Discard(); }

FVoxelHorizonCore::~FVoxelHorizonCore()
{
	vt_horizon_free(Horizon);
}

namespace
{
	TAutoConsoleVariable<int32> Morph(TEXT("voxel.Horizon.Morph"), 1, TEXT("Move newly refined terrain from its parent surface."));

	FVoxelHorizonSurface CopySurface(const VtHorizonTile& Raw)
	{
		FVoxelHorizonSurface Surface;
		Surface.Heights.Append(Raw.column_tops, FVoxelHorizonSurface::Side * FVoxelHorizonSurface::Side);
		Surface.HeightBounds = FVector2f(Raw.min_height, Raw.max_height);
		Surface.CoarseningError = Raw.coarsening_error;
		Surface.bShoreline = (Raw.flags & 1) != 0;
		Surface.bCanMorph = (Raw.flags & 2) != 0;
		return Surface;
	}

	FVoxelHorizonMesh CopyMesh(const VtMesh& Raw)
	{
		FVoxelHorizonMesh Mesh;
		Mesh.Vertices.Reserve(Raw.vertex_count);
		for (size_t Index = 0; Index < Raw.vertex_count; ++Index)
		{
			const uint8* Color = Raw.colors + Index * 4;
			const FColor Linear = FLinearColor::FromSRGBColor(FColor(Color[0], Color[1], Color[2], Color[3])).ToFColor(false);
			FVoxelHorizonVertex Vertex{
				FVector3f(ToUnreal(Raw.positions + Index * 3, 100.0)),
				FPackedNormal(FVector3f(ToUnreal(Raw.tangents + Index * 3, 1.0))),
				FPackedNormal(FVector3f(ToUnreal(Raw.normals + Index * 3, 1.0))), FVector2f(Raw.uvs[Index * 2] * 100.f, Raw.uvs[Index * 2 + 1]), Linear};
			Vertex.Normal.Vector.W = 127;
			Mesh.Vertices.Add(Vertex);
		}
		Mesh.Triangles.Reserve(Raw.index_count);
		for (size_t Index = 0; Index < Raw.index_count; ++Index) { Mesh.Triangles.Add(Raw.indices[Index]); }
		return Mesh;
	}
}

FVoxelHorizonMeshes FVoxelHorizonCore::Mesh(const FIntVector& Tile, const TArray<FVoxelHorizonStrip>& Strips, const TArray<float>& ParentHeights) const
{
	static_assert(sizeof(VtHorizonStrip::blocks) == sizeof(FVoxelHorizonStrip::Blocks));
	const bool bParent = Morph.GetValueOnAnyThread() && ParentHeights.Num() == FVoxelHorizonSurface::Side * FVoxelHorizonSurface::Side;
	const TArray<float> Empty;
	const auto& Parent = bParent ? ParentHeights : Empty;
	const FString Key = Cache->Key(Tile, Strips, Parent);
	FVoxelHorizonMeshes Result;
	if (Cache->Load(Key, Result)) { return Result; }
	TArray<VtHorizonStrip> RawStrips;
	RawStrips.Reserve(Strips.Num());
	for (const auto& Strip : Strips)
	{
		VtHorizonStrip& Raw = RawStrips.AddDefaulted_GetRef();
		Raw.x = Strip.Block.X;
		Raw.z = Strip.Block.Y;
		Raw.level = Strip.Level;
		FMemory::Memcpy(Raw.blocks, Strip.Blocks, sizeof(Raw.blocks));
	}
	VtHorizonTile Raw = vt_horizon_mesh(Horizon, Tile.X, Tile.Y, static_cast<uint8>(Tile.Z), RawStrips.GetData(), RawStrips.Num(), Parent.GetData());
	Result = {CopyMesh(Raw.meshes.solid), CopyMesh(Raw.meshes.liquid), CopySurface(Raw)};
	vt_horizon_tile_free(Raw);
	Cache->Store(Key, Result);
	return Result;
}
