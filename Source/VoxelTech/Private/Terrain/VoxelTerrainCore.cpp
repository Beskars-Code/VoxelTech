#include "Terrain/VoxelTerrainCore.h"

#include "Engine/Texture2D.h"
#include "Bridge/VoxelBridgeConversions.h"
#include "voxeltech_bridge.h"

void FVoxelSectionMesh::Append(const FVoxelSectionMesh& Other, const FVector& Offset)
{
	const int32 First = Vertices.Num();
	for (const FVector& Vertex : Other.Vertices)
	{
		Vertices.Add(Vertex + Offset);
	}
	for (const int32 Index : Other.Triangles)
	{
		Triangles.Add(First + Index);
	}
	Normals.Append(Other.Normals);
	Tangents.Append(Other.Tangents);
	UV0.Append(Other.UV0);
	UV1.Append(Other.UV1);
	UV2.Append(Other.UV2);
	UV3.Append(Other.UV3);
	Colors.Append(Other.Colors);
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
	const VtMesh Raw = vt_terrain_plant_mesh(Terrain, Number);
	if (Raw.vertex_count > 0)
	{
		PlantMeshes.Add(Number, ToUnrealMesh(Raw));
	}
	vt_mesh_free(Raw);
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

FVoxelTerrainCore::~FVoxelTerrainCore()
{
	vt_terrain_free(Terrain);
}

FString FVoxelTerrainCore::HomeWorldType() const
{
	const VtText Id = vt_terrain_home_world_type(Terrain);
	return ToFString(Id);
}

FVoxelSectionMeshes FVoxelTerrainCore::MeshSection(const TArray<uint16>& PaddedBlocks) const
{
	check(PaddedBlocks.Num() == PaddedSide * PaddedSide * PaddedSide);
	const VtChunkMeshes Raw = vt_terrain_mesh(Terrain, PaddedBlocks.GetData());
	FVoxelSectionMeshes Meshes;
	Meshes.Solid = ToUnrealMesh(Raw.solid);
	Meshes.Cutout = ToUnrealMesh(Raw.cutout);
	Meshes.Lit = ToUnrealMesh(Raw.lit);
	Meshes.Details = ToUnrealMesh(Raw.details);
	Meshes.Liquid = ToUnrealMesh(Raw.liquid);
	for (const VtMesh& Owned : {Raw.solid, Raw.cutout, Raw.lit, Raw.details, Raw.liquid})
	{
		vt_mesh_free(Owned);
	}
	FindSpots(PaddedBlocks, Meshes);
	return Meshes;
}

void FVoxelTerrainCore::FindSpots(const TArray<uint16>& PaddedBlocks, FVoxelSectionMeshes& OutMeshes) const
{
	// x fastest, then z, then y, like the blocks. Air (0) is in no map.
	for (int32 Index = 0; Index < SectionBlocks * SectionBlocks * SectionBlocks; ++Index)
	{
		const FIntVector Block(Index % SectionBlocks, Index / (SectionBlocks * SectionBlocks), (Index / SectionBlocks) % SectionBlocks);
		const int32 Padded = (Block.X + 1) + PaddedSide * ((Block.Z + 1) + PaddedSide * (Block.Y + 1));
		AddSpot(PaddedBlocks[Padded], Block, PaddedBlocks[Padded - PaddedSide * PaddedSide] == 0, OutMeshes);
	}
}

void FVoxelTerrainCore::AddSpot(uint16 Number, const FIntVector& Block, bool bAirBelow, FVoxelSectionMeshes& OutMeshes) const
{
	if (PlantMeshes.Contains(Number))
	{
		OutMeshes.Plants.Add({Number, Block});
	}
	if (Lights.Contains(Number))
	{
		OutMeshes.Lights.Add({Number, Block});
	}
	if (AmbientEffects.Contains(Number))
	{
		OutMeshes.EffectSpots.Add({Number, Block, bAirBelow});
	}
}

bool FVoxelTerrainCore::IsLiquid(uint16 Number) const
{
	return vt_terrain_is_liquid(Terrain, Number);
}

FVoxelSectionMesh FVoxelTerrainCore::ToUnrealMesh(const VtMesh& Raw)
{
	FVoxelSectionMesh Mesh;
	const int32 VertexCount = static_cast<int32>(Raw.vertex_count);
	Mesh.Vertices.Reserve(VertexCount);
	Mesh.Normals.Reserve(VertexCount);
	Mesh.Tangents.Reserve(VertexCount);
	Mesh.UV0.Reserve(VertexCount);
	Mesh.UV1.Reserve(VertexCount);
	for (int32 Index = 0; Index < VertexCount; ++Index)
	{
		Mesh.Vertices.Add(ToUnreal(Raw.positions + Index * 3, BlockSize));
		const FVector Normal = ToUnreal(Raw.normals + Index * 3, 1.0);
		const FVector Tangent = ToUnreal(Raw.tangents + Index * 3, 1.0);
		const FVector Bitangent = ToUnreal(Raw.bitangents + Index * 3, 1.0);
		Mesh.Normals.Add(Normal);
		// Unreal derives the bitangent as Normal x Tangent; flip it when the face's v runs the other way.
		Mesh.Tangents.Add(FProcMeshTangent(Tangent, FVector::DotProduct(FVector::CrossProduct(Normal, Tangent), Bitangent) < 0.0));
		Mesh.UV0.Add(FVector2D(Raw.uvs[Index * 2], Raw.uvs[Index * 2 + 1]));
		Mesh.UV1.Add(FVector2D(Raw.tiles[Index], 0.0));
		if (Raw.colors)
		{
			const uint8* Color = Raw.colors + Index * 4;
			Mesh.Colors.Add(FColor(Color[0], Color[1], Color[2], Color[3]));
		}
		if (Raw.neighbors)
		{
			const float* Beside = Raw.neighbors + Index * 4;
			Mesh.UV2.Add(FVector2D(Beside[0], Beside[1]));
			Mesh.UV3.Add(FVector2D(Beside[2], Beside[3]));
		}
	}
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

UTexture2D* FVoxelTerrainCore::CreateTileTexture(const TCHAR* Name, const VtAtlas& Atlas, TFunctionRef<const uint8*(uint32)> MipPixels)
{
	const int32 Width = Atlas.tiles_per_row * Atlas.tile_texels;
	const int32 Height = Atlas.tile_rows * Atlas.tile_texels;
	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_R8G8B8A8, Name);
	Texture->Filter = TF_Nearest;
	Texture->SRGB = true;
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
