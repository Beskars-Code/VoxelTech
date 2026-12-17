#include "Terrain/VoxelTerrainCore.h"

#include "Engine/Texture2D.h"
#include "Bridge/VoxelBridgeConversions.h"
#include "voxeltech_bridge.h"
#include "VoxelLightWorld.h"

static_assert(sizeof(FVoxelCachedSectionVertex) == 52);
static_assert(static_cast<uint8>(EFacingType::Up) == VT_FACING_UP && static_cast<uint8>(EFacingType::West) == VT_FACING_WEST,
	"the database numbers facings as the bridge does");

namespace
{
	template <typename Meshes>
	bool MeshesAreEmpty(const Meshes& Mesh)
	{
		for (const auto* Section : {&Mesh.Solid, &Mesh.Cutout, &Mesh.Lit, &Mesh.Details, &Mesh.Liquid})
		{
			if (!Section->Triangles.IsEmpty()) { return false; }
		}
		return Mesh.Plants.IsEmpty() && Mesh.Lights.IsEmpty();
	}

	FVoxelCachedSectionVertex ReadCachedVertex(const VtMesh& Raw, int32 Index)
	{
		const FVector Normal = ToUnreal(Raw.normals + Index * 3, 1.0);
		const FVector Tangent = ToUnreal(Raw.tangents + Index * 3, 1.0);
		const FVector Bitangent = ToUnreal(Raw.bitangents + Index * 3, 1.0);
		return {FVector3f(ToUnreal(Raw.positions + Index * 3, 1.0)), FVector3f(Normal), FVector3f(Tangent),
			FVector2f(Raw.uvs[Index * 2], Raw.uvs[Index * 2 + 1]), Raw.tiles[Index],
			FVector::DotProduct(FVector::CrossProduct(Normal, Tangent), Bitangent) < 0.0};
	}

	TArray<FColor> CopyColors(const VtMesh& Raw)
	{
		TArray<FColor> Colors;
		if (!Raw.colors) { return Colors; }
		Colors.Reserve(static_cast<int32>(Raw.vertex_count));
		for (size_t Index = 0; Index < Raw.vertex_count; ++Index)
		{
			const uint8* Color = Raw.colors + Index * 4;
			Colors.Add(FColor(Color[0], Color[1], Color[2], Color[3]));
		}
		return Colors;
	}

	void CopyNeighborUVs(const VtMesh& Raw, FVoxelCachedSectionMesh& Mesh)
	{
		if (!Raw.neighbors) { return; }
		Mesh.UV2.Reserve(static_cast<int32>(Raw.vertex_count));
		Mesh.UV3.Reserve(static_cast<int32>(Raw.vertex_count));
		for (size_t Index = 0; Index < Raw.vertex_count; ++Index)
		{
			const float* Beside = Raw.neighbors + Index * 4;
			Mesh.UV2.Add(FVector2f(Beside[0], Beside[1]));
			Mesh.UV3.Add(FVector2f(Beside[2], Beside[3]));
		}
	}
}

bool FVoxelSectionMeshes::IsEmpty() const
{
	return MeshesAreEmpty(*this);
}

bool FVoxelCachedSectionMeshes::IsEmpty() const
{
	return MeshesAreEmpty(*this);
}

int64 FVoxelCachedSectionMesh::Bytes() const
{
	return Vertices.GetAllocatedSize() + Triangles.GetAllocatedSize() + UV2.GetAllocatedSize() + UV3.GetAllocatedSize() + Colors.GetAllocatedSize();
}

int64 FVoxelCachedSectionMeshes::Bytes() const
{
	return Solid.Bytes() + Cutout.Bytes() + Lit.Bytes() + Details.Bytes() + Liquid.Bytes()
		+ Plants.GetAllocatedSize() + Lights.GetAllocatedSize() + EffectSpots.GetAllocatedSize();
}

int64 FVoxelCachedSectionMeshes::VertexCount() const
{
	return int64(Solid.Vertices.Num()) + Cutout.Vertices.Num() + Lit.Vertices.Num() + Details.Vertices.Num() + Liquid.Vertices.Num();
}

void FVoxelCachedSectionMesh::AppendTo(FVoxelSectionMesh& Mesh, const FVector& Offset) const
{
	// No exact Reserve: a column appends many sections, and growing geometrically avoids a copy per section.
	const int32 First = Mesh.Vertices.Num();
	for (const FVoxelCachedSectionVertex& Vertex : Vertices)
	{
		Mesh.Vertices.Add(FVector(Vertex.PositionBlocks) * FVoxelTerrainCore::BlockSize + Offset);
		Mesh.Normals.Add(FVector(Vertex.Normal));
		Mesh.Tangents.Add(FProcMeshTangent(FVector(Vertex.Tangent), Vertex.bFlipTangentY));
		Mesh.UV0.Add(FVector2D(Vertex.UV0));
		Mesh.UV1.Add(FVector2D(Vertex.Tile, 0.0));
	}
	for (int32 Index : Triangles) { Mesh.Triangles.Add(First + Index); }
	for (const FVector2f& UV : UV2) { Mesh.UV2.Add(FVector2D(UV)); }
	for (const FVector2f& UV : UV3) { Mesh.UV3.Add(FVector2D(UV)); }
	Mesh.Colors.Append(Colors);
}

TSharedPtr<FVoxelTerrainCore, ESPMode::ThreadSafe> FVoxelTerrainCore::Create(
	const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, FString& OutError)
{
	const FVoxelBridgeDefinitions Definitions(Files, Palette);
	char* Error = nullptr;
	VtTerrain* Terrain = vt_terrain_new(Definitions.Files.GetData(), Definitions.Files.Num(), Definitions.Palette.GetData(), Definitions.Palette.Num(), &Error);
	if (!Terrain)
	{
		OutError = UTF8_TO_TCHAR(Error);
		vt_free_error(Error);
		return nullptr;
	}
	TSharedPtr<FVoxelTerrainCore, ESPMode::ThreadSafe> Core = MakeShareable(new FVoxelTerrainCore(Terrain));
	for (const FBlockPaletteType& Entry : Palette)
	{
		Core->ReadBlock(Entry.Number);
	}
	return Core;
}

void FVoxelTerrainCore::ReadBlock(uint16 Number)
{
	const VtFluid Fluid = vt_terrain_fluid(Terrain, Number);
	if (Fluid.family != 0)
	{
		Fluids.Add(Number, {Fluid.family, Fluid.amount, Fluid.falling != 0, Fluid.contact != 0, Fluid.waterfall != 0, Fluid.spacing, Fluid.interval});
	}
	KeepMesh(Number, vt_terrain_plant_mesh(Terrain, Number), PlantMeshes);
	KeepMesh(Number, vt_terrain_wall_mesh(Terrain, Number), WallMeshes);
	const VtLight Light = vt_terrain_light(Terrain, Number);
	if (Light.level > 0)
	{
		Lights.Add(Number, {Light.level, FColor(Light.color[0], Light.color[1], Light.color[2]), Light.flicker});
	}
	if (vt_terrain_has_ambient_effects(Terrain, Number))
	{
		AmbientEffects.Add(Number);
	}
}

void FVoxelTerrainCore::KeepMesh(uint16 Number, const VtMesh& Raw, TMap<uint16, FVoxelSectionMesh>& Meshes)
{
	if (Raw.vertex_count > 0)
	{
		Meshes.Add(Number, ToUnrealMesh(Raw));
	}
	vt_mesh_free(Raw);
}

FVoxelTerrainCore::~FVoxelTerrainCore()
{
	vt_terrain_free(Terrain);
}

FString FVoxelTerrainCore::HomeWorldType() const
{
	const VtText Id = vt_terrain_home_world_type(Terrain);
	return ToFString(Id);
}

FVoxelCachedSectionMeshes FVoxelTerrainCore::MeshSection(const TArray<uint16>& PaddedBlocks, const TArray<EFacingType>& Facings, const TArray<uint16>& CellParts) const
{
	check(PaddedBlocks.Num() == PaddedSide * PaddedSide * PaddedSide);
	check(Facings.Num() == PaddedBlocks.Num());
	static_assert(sizeof(EFacingType) == sizeof(uint8));
	const VtChunkMeshes Raw = vt_terrain_mesh(Terrain, PaddedBlocks.GetData(), reinterpret_cast<const uint8*>(Facings.GetData()));
	FVoxelCachedSectionMeshes Meshes;
	Meshes.Solid = ToCachedMesh(Raw.solid);
	Meshes.Cutout = ToCachedMesh(Raw.cutout);
	Meshes.Lit = ToCachedMesh(Raw.lit);
	Meshes.Details = ToCachedMesh(Raw.details);
	Meshes.Liquid = ToCachedMesh(Raw.liquid);
	for (const VtMesh& Owned : {Raw.solid, Raw.cutout, Raw.lit, Raw.details, Raw.liquid})
	{
		vt_mesh_free(Owned);
	}
	FindSpots(PaddedBlocks, Facings, CellParts, Meshes);
	return Meshes;
}

void FVoxelTerrainCore::FindSpots(const TArray<uint16>& PaddedBlocks, const TArray<EFacingType>& Facings, const TArray<uint16>& CellParts, FVoxelSectionSpots& OutSpots) const
{
	// x fastest, then z, then y, like the blocks. Air (0) is in no map.
	TSet<FIntVector> LitFluidPatches;
	for (int32 Index = 0; Index < SectionBlocks * SectionBlocks * SectionBlocks; ++Index)
	{
		if (!CellParts.IsEmpty() && CellParts[Index] != 0) { continue; }
		const FIntVector Block(Index % SectionBlocks, Index / (SectionBlocks * SectionBlocks), (Index / SectionBlocks) % SectionBlocks);
		const int32 Padded = (Block.X + 1) + PaddedSide * ((Block.Z + 1) + PaddedSide * (Block.Y + 1));
		const EFacingType Facing = Facings[Padded];
		const uint16 Number = PaddedBlocks[Padded];
		const bool bLit = ShinesFrom(Number, Block, PaddedBlocks[Padded + PaddedSide * PaddedSide], LitFluidPatches);
		AddSpot({Number, Block, Facing, Parts(Number) == 1}, PaddedBlocks[Padded - PaddedSide * PaddedSide] == 0, bLit, OutSpots);
		AddFluidSpots(Number, Block, Padded, PaddedBlocks, OutSpots);
	}
}

bool FVoxelTerrainCore::ShinesFrom(uint16 Number, const FIntVector& Block, uint16 Above, TSet<FIntVector>& LitFluidPatches) const
{
	// A glowing fluid (lava) lights only from its open surface, once per 3 by 3 patch of it, so a lake is not a light per block.
	if (!Lights.Contains(Number) || !IsLiquid(Number))
	{
		return true;
	}
	const FIntVector Patch(Block.X / 3, Block.Y, Block.Z / 3);
	if (IsLiquid(Above) || LitFluidPatches.Contains(Patch))
	{
		return false;
	}
	LitFluidPatches.Add(Patch);
	return true;
}

void FVoxelTerrainCore::AddSpot(const FVoxelBlockSpot& Spot, bool bAirBelow, bool bLit, FVoxelSectionSpots& OutSpots) const
{
	if (PlantMeshes.Contains(Spot.Number))
	{
		OutSpots.Plants.Add(Spot);
	}
	if (bLit && Lights.Contains(Spot.Number))
	{
		OutSpots.Lights.Add(Spot);
	}
	if (AmbientEffects.Contains(Spot.Number) && !Fluids.Contains(Spot.Number))
	{
		OutSpots.EffectSpots.Add({Spot.Number, Spot.Block, bAirBelow, Spot.Facing});
	}
}

const FVoxelFluid* FVoxelTerrainCore::Fluid(uint16 Number) const
{
	return Fluids.Find(Number);
}

void FVoxelTerrainCore::FluidHeights(const uint16* Cells, const FIntVector& Block, float* Out) const
{
	const int32 Coordinates[] = {Block.X, Block.Y, Block.Z};
	vt_terrain_fluid_heights(Terrain, Cells, Coordinates, Out);
}

void FVoxelTerrainCore::AddFluidSpots(uint16 Number, const FIntVector& Block, int32 Padded, const TArray<uint16>& Blocks, FVoxelSectionSpots& Out) const
{
	const FVoxelFluid* Info = Fluid(Number);
	if (!Info) { return; }
	AddFluidSurface(Number, Block, Padded, Blocks, Out);
	AddFluidImpact(Number, *Info, Block, Padded, Blocks, Out);
}

void FVoxelTerrainCore::AddFluidSurface(uint16 Number, const FIntVector& Block, int32 Padded, const TArray<uint16>& Blocks, FVoxelSectionSpots& Out) const
{
	constexpr int32 Layer = PaddedSide * PaddedSide;
	if (Blocks[Padded + Layer] != 0 || !AmbientEffects.Contains(Number)) { return; }
	uint16 Cells[18];
	for (int32 Index = 0; Index < 18; ++Index)
	{
		Cells[Index] = Blocks[Padded + Index % 3 - 1 + (Index / 3 % 3 - 1) * PaddedSide + (Index / 9) * Layer];
	}
	float Heights[4];
	FluidHeights(Cells, Block, Heights);
	Out.EffectSpots.Add({Number, Block, false, EFacingType::Up, (Heights[0] + Heights[3]) * 0.5f - 30.f / 31.f, false});
}

namespace
{
	bool IsFallingColumn(const FVoxelFluid& Fluid, const FVoxelFluid* Upper)
	{
		if (!Fluid.bWaterfall || !Fluid.bFalling) { return false; }
		if (!Upper) { return false; }
		return Upper->Family == Fluid.Family && Upper->bFalling;
	}

	bool IsImpactPool(const FVoxelFluid& Fluid, const FVoxelFluid& Lower)
	{
		return Lower.Family == Fluid.Family && !Lower.bFalling;
	}
}

bool FVoxelTerrainCore::IsOpenPool(const FVoxelFluid& Info, int32 Padded, const TArray<uint16>& Blocks) const
{
	const FVoxelFluid* Neighbor = Fluid(Blocks[Padded]);
	if (!Neighbor) { return false; }
	return IsImpactPool(Info, *Neighbor) && Blocks[Padded + PaddedSide * PaddedSide] == 0;
}

TOptional<float> FVoxelTerrainCore::ImpactSurface(const FVoxelFluid& Info, int32 Padded, const TArray<uint16>& Blocks) const
{
	const int32 Sides[] = {-1, 1, -PaddedSide, PaddedSide};
	bool bOpen = false;
	for (int32 Offset : Sides)
	{
		if (IsOpenPool(Info, Padded + Offset, Blocks)) { return 1.f; }
		bOpen |= Blocks[Padded + Offset] == 0;
	}
	if (!bOpen) { return {}; }
	return 0.f;
}

TOptional<float> FVoxelTerrainCore::ImpactHeight(const FVoxelFluid& Info, uint16 Below, float OpenSurface) const
{
	const FVoxelFluid* Lower = Fluid(Below);
	if (Lower)
	{
		return IsImpactPool(Info, *Lower) ? TOptional<float>(0.f) : TOptional<float>();
	}
	if (Below == 0 || IsPlant(Below)) { return {}; }
	return OpenSurface;
}

void FVoxelTerrainCore::AddFluidImpact(uint16 Number, const FVoxelFluid& Info, const FIntVector& Block, int32 Padded, const TArray<uint16>& Blocks, FVoxelSectionSpots& Out) const
{
	constexpr int32 Layer = PaddedSide * PaddedSide;
	if (!IsFallingColumn(Info, Fluid(Blocks[Padded + Layer]))) { return; }
	const TOptional<float> Surface = ImpactSurface(Info, Padded, Blocks);
	if (!Surface) { return; }
	const TOptional<float> Height = ImpactHeight(Info, Blocks[Padded - Layer], *Surface);
	if (Height) { Out.EffectSpots.Add({Number, Block, false, EFacingType::Up, *Height, true}); }
}

bool FVoxelFacing::IsSide(EFacingType Facing)
{
	return Facing != EFacingType::Up && Facing != EFacingType::Down;
}

int32 FVoxelFacing::PlantTurns(uint16 Number, const FIntVector& Block, EFacingType Facing, bool bSingleCell)
{
	if (IsSide(Facing))
	{
		return static_cast<int32>(Facing) - static_cast<int32>(EFacingType::North);
	}
	if (!bSingleCell)
	{
		return 0;
	}
	constexpr int32 Side = FVoxelTerrainCore::SectionBlocks;
	const FIntVector InColumn((Block.X % Side + Side) % Side, Block.Y, (Block.Z % Side + Side) % Side);
	return HashCombineFast(GetTypeHash(InColumn), Number) & 3;
}

bool FVoxelTerrainCore::AimHits(uint16 Number, EFacingType Facing, int32 Turns, const FVector& Origin, const FVector& Direction) const
{
	const float From[3] = {static_cast<float>(Origin.X), static_cast<float>(Origin.Y), static_cast<float>(Origin.Z)};
	const float Along[3] = {static_cast<float>(Direction.X), static_cast<float>(Direction.Y), static_cast<float>(Direction.Z)};
	return vt_terrain_aim_hits(Terrain, Number, static_cast<uint8>(Facing), static_cast<uint8>(Turns), From, Along);
}

FBox FVoxelTerrainCore::AimBox(uint16 Number, EFacingType Facing, int32 Turns) const
{
	const VtBox Box = vt_terrain_aim_box(Terrain, Number, static_cast<uint8>(Facing), static_cast<uint8>(Turns));
	return FBox(FVector(Box.low[0], Box.low[1], Box.low[2]), FVector(Box.high[0], Box.high[1], Box.high[2]));
}

FIntVector FVoxelTerrainCore::PartOffset(uint16 Number, EFacingType Facing, uint16 Part) const
{
	int32 Offset[3] = {0, 0, 0};
	vt_terrain_part_offset(Terrain, Number, static_cast<uint8>(Facing), Part, Offset);
	return FIntVector(Offset[0], Offset[1], Offset[2]);
}

uint16 FVoxelTerrainCore::Parts(uint16 Number) const
{
	return vt_terrain_parts(Terrain, Number);
}

bool FVoxelTerrainCore::IsLiquid(uint16 Number) const
{
	return vt_terrain_is_liquid(Terrain, Number);
}

bool FVoxelTerrainCore::IsSeeThrough(uint16 Number) const
{
	return vt_terrain_is_see_through(Terrain, Number);
}

TOptional<FColor> FVoxelTerrainCore::TopColor(uint16 Number, EFacingType Facing) const
{
	const VtTopColor Top = vt_terrain_top_color(Terrain, Number, static_cast<uint8>(Facing));
	if (!Top.found)
	{
		return {};
	}
	return FColor(Top.color[0], Top.color[1], Top.color[2]);
}

FVoxelSectionMesh FVoxelTerrainCore::ToUnrealMesh(const VtMesh& Raw)
{
	FVoxelSectionMesh Mesh;
	ToCachedMesh(Raw).AppendTo(Mesh, FVector::ZeroVector);
	return Mesh;
}

FVoxelCachedSectionMesh FVoxelTerrainCore::ToCachedMesh(const VtMesh& Raw)
{
	FVoxelCachedSectionMesh Mesh;
	const int32 VertexCount = static_cast<int32>(Raw.vertex_count);
	Mesh.Vertices.Reserve(VertexCount);
	for (int32 Index = 0; Index < VertexCount; ++Index)
	{
		Mesh.Vertices.Add(ReadCachedVertex(Raw, Index));
	}
	Mesh.Colors = CopyColors(Raw);
	CopyNeighborUVs(Raw, Mesh);
	// Swapping y and z mirrors the mesh, which turns counter-clockwise triangles clockwise:
	// the order Unreal draws as front faces. So the indices carry over as they are.
	Mesh.Triangles.Reserve(static_cast<int32>(Raw.index_count));
	for (size_t Index = 0; Index < Raw.index_count; ++Index)
	{
		Mesh.Triangles.Add(static_cast<int32>(Raw.indices[Index]));
	}
	return Mesh;
}

UTexture2D* FVoxelTerrainCore::CreateAtlasTexture() const
{
	return CreateTileTexture(TEXT("VoxelTileAtlas"), vt_terrain_atlas(Terrain), [this](uint32 Level) { return vt_terrain_atlas_mip(Terrain, Level); });
}

UTexture2D* FVoxelTerrainCore::CreateDetailsTexture() const
{
	return CreateTileTexture(TEXT("VoxelDetailsAtlas"), vt_terrain_details_atlas(Terrain), [this](uint32) { return vt_terrain_details_atlas_pixels(Terrain); });
}

UTexture2D* FVoxelTerrainCore::CreateSurfaceTexture() const
{
	return CreateTileTexture(TEXT("VoxelSurfaceAtlas"), vt_terrain_atlas(Terrain),
		[this](uint32 Level) { return vt_terrain_surface_atlas_mip(Terrain, Level); }, false);
}

UTexture2D* FVoxelTerrainCore::CreateAppearanceTexture() const
{
	VtAtlas Layout = vt_terrain_atlas(Terrain);
	Layout.tile_texels = 1;
	Layout.mip_count = 1;
	return CreateTileTexture(TEXT("VoxelFluidAppearance"), Layout,
		[this](uint32) { return vt_terrain_appearance_pixels(Terrain); }, false);
}

UTexture2D* FVoxelTerrainCore::CreateDetailsSurfaceTexture() const
{
	return CreateTileTexture(TEXT("VoxelDetailsSurfaceAtlas"), vt_terrain_details_atlas(Terrain),
		[this](uint32) { return vt_terrain_details_surface_pixels(Terrain); }, false);
}

UTexture2D* FVoxelTerrainCore::CreateTileTexture(const TCHAR* Name, const VtAtlas& Atlas, TFunctionRef<const uint8*(uint32)> MipPixels, bool bColors)
{
	const int32 Width = Atlas.tiles_per_row * Atlas.tile_texels;
	const int32 Height = Atlas.tile_rows * Atlas.tile_texels;
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_R8G8B8A8, Name);
	Texture->Filter = TF_Nearest;
	Texture->SRGB = bColors;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;

	FTexturePlatformData* Data = Texture->GetPlatformData();
	for (uint32 Level = 0; Level < Atlas.mip_count; ++Level)
	{
		const int32 MipWidth = Width >> Level;
		const int32 MipHeight = Height >> Level;
		if (Level > 0)
		{
			Data->Mips.Add(new FTexture2DMipMap(MipWidth, MipHeight, 1));
		}
		FTexture2DMipMap& Mip = Data->Mips[Level];
		const int64 Bytes = static_cast<int64>(MipWidth) * MipHeight * 4;
		void* Pixels = Mip.BulkData.Lock(LOCK_READ_WRITE);
		Pixels = Mip.BulkData.Realloc(Bytes);
		FMemory::Memcpy(Pixels, MipPixels(Level), Bytes);
		Mip.BulkData.Unlock();
	}
	Texture->UpdateResource();
	return Texture;
}

FVoxelDetailAtlas FVoxelTerrainCore::CreateDetailAtlas() const
{
	const VtVoxelAtlas Raw = vt_terrain_voxel_atlas(Terrain);
	FVoxelDetailAtlas Atlas;
	Atlas.SlicesPerRow = Raw.slices_per_row;
	Atlas.Size = FIntPoint(Raw.width, Raw.height);
	Atlas.Texture = UTexture2D::CreateTransient(Raw.width, Raw.height, PF_R8G8B8A8, TEXT("VoxelDetailAtlas"));
	// One texel per voxel, read only up close: no filtering, no mips.
	Atlas.Texture->Filter = TF_Nearest;
	Atlas.Texture->SRGB = true;
	Atlas.Texture->AddressX = TA_Clamp;
	Atlas.Texture->AddressY = TA_Clamp;
	FTexture2DMipMap& Mip = Atlas.Texture->GetPlatformData()->Mips[0];
	const int64 Bytes = static_cast<int64>(Raw.width) * Raw.height * 4;
	Mip.BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(Mip.BulkData.Realloc(Bytes), Raw.pixels, Bytes);
	Mip.BulkData.Unlock();
	Atlas.Texture->UpdateResource();
	return Atlas;
}

TArray<FVoxelLightBlock> FVoxelTerrainCore::LightBlocks() const
{
	static_assert(sizeof(FVoxelLightBlock) == sizeof(VtLightBlock), "FVoxelLightBlock mirrors VtLightBlock");
	TArray<FVoxelLightBlock> Blocks;
	Blocks.SetNumZeroed(static_cast<int32>(vt_terrain_light_blocks(Terrain, nullptr, 0)));
	vt_terrain_light_blocks(Terrain, reinterpret_cast<VtLightBlock*>(Blocks.GetData()), Blocks.Num());
	return Blocks;
}

FVoxelAtlasLayout FVoxelTerrainCore::AtlasLayout() const
{
	return ToLayout(vt_terrain_atlas(Terrain));
}

FVoxelAtlasLayout FVoxelTerrainCore::DetailsLayout() const
{
	return ToLayout(vt_terrain_details_atlas(Terrain));
}

FVoxelAtlasLayout FVoxelTerrainCore::ToLayout(const VtAtlas& Atlas)
{
	FVoxelAtlasLayout Layout;
	Layout.TilesPerRow = Atlas.tiles_per_row;
	Layout.TileRows = Atlas.tile_rows;
	Layout.PatternTexels = Atlas.tile_texels - 1;
	Layout.TileFill = static_cast<float>(Atlas.tile_texels - 1) / Atlas.tile_texels;
	Layout.ReliefDepth = Atlas.relief_depth;
	return Layout;
}
