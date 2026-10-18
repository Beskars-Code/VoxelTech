#include "Horizon/Cache/VoxelHorizonCodec.h"

#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
	constexpr uint32 Magic = 0x48435456;
	bool Header(FArchive& Ar, uint32 Kind)
	{
		uint32 StoredMagic = Magic, Version = VoxelHorizonCodec::Version, StoredKind = Kind;
		Ar << StoredMagic << Version << StoredKind;
		return StoredMagic == Magic && Version == VoxelHorizonCodec::Version && StoredKind == Kind;
	}

	bool Count(FArchive& Ar, int32& Value, uint32 Stride, uint64 Limit)
	{
		Ar << Value;
		if (Value < 0 || static_cast<uint64>(Value) > Limit) { Ar.SetError(); return false; }
		if (Ar.IsLoading() && int64(Value) * Stride > Ar.TotalSize() - Ar.Tell()) { Ar.SetError(); return false; }
		return !Ar.IsError();
	}

	void Runs(FArchive& Ar, TArray<FVoxelHorizonBlockRun>& Values, uint64 Limit)
	{
		int32 Size = Values.Num();
		if (!Count(Ar, Size, 9, Limit)) { return; }
		if (Ar.IsLoading()) { Values.Reserve(Size); Values.SetNumUninitialized(Size); }
		for (auto& Run : Values)
		{
			Ar << Run.Bottom << Run.Top << Run.Number << Run.Part << Run.Facing;
			if (Ar.IsLoading()) { Run.Reserved = 0; }
		}
	}

	void Faces(FArchive& Ar, FVoxelHorizonMesh& Mesh, uint64 Limit)
	{
		int32 Size = Mesh.Faces.Num();
		if (!Count(Ar, Size, 16, Limit)) { return; }
		if (Ar.IsLoading()) { Mesh.Faces.SetNumUninitialized(Size); }
		for (auto& Face : Mesh.Faces) { Ar << Face.Origin << Face.Extent << Face.HeightAndTile << Face.Color; }
	}

	void Metadata(FArchive& Ar, FVoxelHorizonMeshes& Meshes)
	{
		Ar << Meshes.Grid.CellStrideBlocks << Meshes.Grid.ClipMinXZBlocks << Meshes.Grid.ClipMaxXZBlocks;
		Ar << Meshes.Surface.HeightBounds << Meshes.Surface.CoarseningError << Meshes.Surface.bShoreline << Meshes.Surface.bUniformWater;
	}

	bool ValidFace(const FVoxelHorizonFace& Face)
	{
		if (((Face.Origin >> 16) & 255) >= 6) { return false; }
		if ((Face.Origin & 255) > 15 || ((Face.Origin >> 8) & 255) > 15) { return false; }
		return (Face.Extent & 65535) != 0 && (Face.Extent >> 16) != 0;
	}

	bool ValidFaces(const FVoxelHorizonMesh& Mesh)
	{
		return !Mesh.Faces.ContainsByPredicate([](const auto& Face) { return !ValidFace(Face); });
	}

	bool ValidAxis(float Low, float High, float Span) { return Low >= 0 && High >= Low && High <= Span; }

	bool ValidGrid(const FVoxelHorizonGrid& Grid)
	{
		if (!FMath::IsFinite(Grid.CellStrideBlocks) || Grid.CellStrideBlocks <= 0) { return false; }
		if (Grid.ClipMinXZBlocks.ContainsNaN() || Grid.ClipMaxXZBlocks.ContainsNaN()) { return false; }
		return ValidAxis(Grid.ClipMinXZBlocks.X, Grid.ClipMaxXZBlocks.X, Grid.CellStrideBlocks * 15)
			&& ValidAxis(Grid.ClipMinXZBlocks.Y, Grid.ClipMaxXZBlocks.Y, Grid.CellStrideBlocks * 15);
	}

	bool ValidMetadata(const FVoxelHorizonMeshes& Meshes)
	{
		if (!ValidGrid(Meshes.Grid)) { return false; }
		if (Meshes.Surface.HeightBounds.ContainsNaN() || !FMath::IsFinite(Meshes.Surface.CoarseningError)) { return false; }
		return Meshes.Surface.HeightBounds.X <= Meshes.Surface.HeightBounds.Y;
	}

	bool ValidTile(const FVoxelHorizonMeshes& Meshes)
	{
		return ValidMetadata(Meshes) && ValidFaces(Meshes.Solid) && ValidFaces(Meshes.Cutout) && ValidFaces(Meshes.Water);
	}

	bool SourceBody(FArchive& Ar, FVoxelHorizonVolumeContext& Context, const FVoxelHorizonVolumeContext& Expected,
		FVoxelHorizonVolumeData& Data, uint64 MaxRuns)
	{
		uint8 Provenance = 0;
		Ar << Context.Tile.X << Context.Tile.Y << Context.Tile.Z << Context.Height << Provenance;
		Context.Provenance = static_cast<EVoxelHorizonProvenance>(Provenance);
		if (Context.Tile != Expected.Tile || Context.Height != Expected.Height) { return false; }
		for (uint32& Offset : Data.ColumnOffsets) { Ar << Offset; }
		Runs(Ar, Data.Runs, MaxRuns);
		return !Ar.IsError() && Ar.AtEnd();
	}
}

TArray<uint8> VoxelHorizonCodec::EncodeSource(const FVoxelHorizonVolume& Volume, const FSHAHash& Fingerprint)
{
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	Header(Ar, 1);
	FSHAHash Stamp = Fingerprint, Identity = Volume.GetIdentity();
	Ar.Serialize(Stamp.Hash, sizeof(Stamp.Hash));
	Ar.Serialize(Identity.Hash, sizeof(Identity.Hash));
	auto Context = Volume.GetContext();
	uint8 Provenance = static_cast<uint8>(Context.Provenance);
	Ar << Context.Tile.X << Context.Tile.Y << Context.Tile.Z << Context.Height << Provenance;
	const auto& Data = Volume.GetData();
	for (uint32 Offset : Data.ColumnOffsets) { Ar << Offset; }
	Runs(Ar, const_cast<TArray<FVoxelHorizonBlockRun>&>(Data.Runs), MaxPayloadBytes / 9);
	return Bytes;
}

FVoxelHorizonVolumePtr VoxelHorizonCodec::DecodeSource(const TArray<uint8>& Bytes, const FVoxelHorizonVolumeContext& Expected,
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, uint64 MaxRuns, FSHAHash& Fingerprint)
{
	FMemoryReader Ar(Bytes);
	if (!Header(Ar, 1)) { return {}; }
	FSHAHash Identity;
	Ar.Serialize(Fingerprint.Hash, sizeof(Fingerprint.Hash));
	Ar.Serialize(Identity.Hash, sizeof(Identity.Hash));
	auto Context = Expected;
	FVoxelHorizonVolumeData Data;
	if (!SourceBody(Ar, Context, Expected, Data, MaxRuns)) { return {}; }
	FString Error;
	auto Volume = FVoxelHorizonVolume::Create(Context, MoveTemp(Data), MoveTemp(Memory), Error);
	if (!Volume.IsValid()) { return {}; }
	if (Volume->GetIdentity() != Identity) { return {}; }
	return Volume;
}

TArray<uint8> VoxelHorizonCodec::EncodeFaces(const FVoxelHorizonMeshes& Meshes)
{
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	Header(Ar, 2);
	auto& Value = const_cast<FVoxelHorizonMeshes&>(Meshes);
	Faces(Ar, Value.Solid, MaxPayloadBytes / 16);
	Faces(Ar, Value.Cutout, MaxPayloadBytes / 16);
	Faces(Ar, Value.Water, MaxPayloadBytes / 16);
	Metadata(Ar, Value);
	return Bytes;
}

bool VoxelHorizonCodec::DecodeFaces(const TArray<uint8>& Bytes, FVoxelHorizonMeshes& Meshes, uint64 MaxFaces)
{
	FMemoryReader Ar(Bytes);
	if (!Header(Ar, 2)) { return false; }
	Faces(Ar, Meshes.Solid, MaxFaces);
	Faces(Ar, Meshes.Cutout, MaxFaces - static_cast<uint64>(Meshes.Solid.Faces.Num()));
	Faces(Ar, Meshes.Water, MaxFaces - static_cast<uint64>(Meshes.Solid.Faces.Num()) - static_cast<uint64>(Meshes.Cutout.Faces.Num()));
	Metadata(Ar, Meshes);
	return !Ar.IsError() && Ar.AtEnd() && ValidTile(Meshes);
}
