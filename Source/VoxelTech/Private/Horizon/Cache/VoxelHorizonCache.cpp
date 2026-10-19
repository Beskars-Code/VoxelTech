#include "Horizon/Cache/VoxelHorizonCache.h"

#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "voxeltech_bridge.h"

namespace
{
	constexpr uint32 Magic = 0x31544856; // "VHT1"
	constexpr uint32 Version = 3;
	constexpr int64 MaxFileBytes = 64ll * 1024 * 1024;
	TAutoConsoleVariable<int32> DiskCache(TEXT("voxel.Horizon.DiskCache"), 1,
		TEXT("Keep built far tiles on disk (Saved/HorizonCache) and reuse them. Zero builds every tile, to measure generation."));
	TAutoConsoleVariable<int32> DiskCacheMiB(TEXT("voxel.Horizon.DiskCacheMiB"), 1024,
		TEXT("How much far tiles may take on disk; the oldest go first, checked at start."));

	FString WorldKey(TArray<FDefinitionFileType> Files, TArray<FBlockPaletteType> Palette, uint64 Seed)
	{
		Files.Sort([](const auto& A, const auto& B) { return A.Path.Compare(B.Path, ESearchCase::CaseSensitive) < 0; });
		Palette.Sort([](const auto& A, const auto& B) { return A.Number < B.Number; });
		TArray<uint8> Bytes;
		FMemoryWriter Archive(Bytes);
		uint32 Format = Version;
		// The code that makes the tiles, hashed when the bridge is built: changing it starts a fresh folder.
		uint64 Generator = vt_horizon_generator_hash();
		int32 FileCount = Files.Num(), PaletteCount = Palette.Num();
		Archive << Format << Generator << Seed << FileCount << PaletteCount;
		for (auto& File : Files) { Archive << File.Path << File.Text; }
		for (auto& Entry : Palette) { Archive << Entry.Number << Entry.Variant; }
		FSHAHash Hash;
		FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num(), Hash.Hash);
		return Hash.ToString();
	}

	void Write(FArchive& Archive, const FVoxelHorizonTileMesh& Mesh)
	{
		uint32 Format = Magic, Revision = Version;
		uint8 Level = Mesh.Key.Level;
		int32 X = Mesh.Key.X, Z = Mesh.Key.Z, NodeCount = Mesh.Nodes.Num(), DetailError = Mesh.DetailError;
		Archive << Format << Revision << Level << X << Z << NodeCount << DetailError;
		for (const FVoxelHorizonNodeMesh& Node : Mesh.Nodes)
		{
			int32 Number = Node.Node, Low = Node.Low, High = Node.High, QuadCount = Node.Quads.Num(), SurfaceCount = Node.Surfaces.Num();
			uint32 Counts[VoxelHorizonDraw::Buckets];
			FMemory::Memcpy(Counts, Node.Counts, sizeof(Counts));
			Archive << Number << Low << High << QuadCount << SurfaceCount;
			Archive.Serialize(Counts, sizeof(Counts));
			// A writing archive only reads the quads and surfaces.
			Archive.Serialize(const_cast<FVoxelHorizonQuad*>(Node.Quads.GetData()), QuadCount * sizeof(FVoxelHorizonQuad));
			Archive.Serialize(const_cast<FVoxelHorizonSurface*>(Node.Surfaces.GetData()), SurfaceCount * sizeof(FVoxelHorizonSurface));
		}
	}

	/** Reads a tile's header into NodeCount: false when the file is of another key or version, or damaged. */
	bool ReadHeader(FArchive& Archive, const FVoxelHorizonTileKey& Key, int32& NodeCount, int32& DetailError)
	{
		uint32 Format = 0, Revision = 0;
		uint8 Level = 0;
		int32 X = 0, Z = 0;
		Archive << Format << Revision << Level << X << Z << NodeCount << DetailError;
		return !(Archive.IsError() || Format != Magic || Revision != Version || !(FVoxelHorizonTileKey{X, Z, Level} == Key) || NodeCount < 0 || NodeCount > 64);
	}

	bool CountsMatch(const FVoxelHorizonNodeMesh& Node, int32 QuadCount, int32 SurfaceCount)
	{
		uint64 Counted = 0;
		for (uint32 Count : Node.Counts) { Counted += Count; }
		return QuadCount >= 0 && Counted == uint64(QuadCount) && (SurfaceCount == 0 || SurfaceCount == QuadCount);
	}

	/** Reads one node into Node: false when counts do not match its arrays or the file is too short for them. */
	bool ReadNode(FArchive& Archive, FVoxelHorizonNodeMesh& Node)
	{
		int32 QuadCount = 0, SurfaceCount = 0;
		Archive << Node.Node << Node.Low << Node.High << QuadCount << SurfaceCount;
		Archive.Serialize(Node.Counts, sizeof(Node.Counts));
		if (Archive.IsError() || !CountsMatch(Node, QuadCount, SurfaceCount)) { return false; }
		const int64 QuadBytes = int64(QuadCount) * sizeof(FVoxelHorizonQuad);
		const int64 SurfaceBytes = int64(SurfaceCount) * sizeof(FVoxelHorizonSurface);
		if (QuadBytes + SurfaceBytes > Archive.TotalSize() - Archive.Tell()) { return false; }
		Node.Quads.SetNumUninitialized(QuadCount);
		Archive.Serialize(Node.Quads.GetData(), QuadBytes);
		Node.Surfaces.SetNumUninitialized(SurfaceCount);
		Archive.Serialize(Node.Surfaces.GetData(), SurfaceBytes);
		return true;
	}

	/** A stored tile, or unset when the file is of another key, version or damaged. */
	TOptional<FVoxelHorizonTileMesh> Read(FArchive& Archive, const FVoxelHorizonTileKey& Key)
	{
		int32 NodeCount = 0;
		FVoxelHorizonTileMesh Mesh;
		Mesh.Key = Key;
		if (!ReadHeader(Archive, Key, NodeCount, Mesh.DetailError)) { return {}; }
		for (int32 Index = 0; Index < NodeCount; ++Index)
		{
			if (!ReadNode(Archive, Mesh.Nodes.AddDefaulted_GetRef())) { return {}; }
		}
		if (Archive.IsError() || Archive.Tell() != Archive.TotalSize()) { return {}; }
		return Mesh;
	}

	struct FCachedFile { FString Path; FDateTime Modified; int64 Size; };

	/** Every file under the cache folder; Total gets their sizes added up. */
	TArray<FCachedFile> ListFiles(const FString& Root, int64& Total)
	{
		TArray<FCachedFile> Files;
		IFileManager::Get().IterateDirectoryStatRecursively(*Root, [&](const TCHAR* Path, const FFileStatData& Stat)
		{
			if (!Stat.bIsDirectory)
			{
				Files.Add({Path, Stat.ModificationTime, Stat.FileSize});
				Total += Stat.FileSize;
			}
			return true;
		});
		return Files;
	}

	/** Deletes files until Total is at most Target: those outside the Current world folder first, then the least recently used. */
	void DeleteOldest(TArray<FCachedFile>& Files, const FString& Current, int64 Total, int64 Target)
	{
		Files.Sort([&Current](const FCachedFile& A, const FCachedFile& B)
		{
			const bool bOtherA = !A.Path.StartsWith(Current), bOtherB = !B.Path.StartsWith(Current);
			return bOtherA != bOtherB ? bOtherA : A.Modified < B.Modified;
		});
		for (const FCachedFile& File : Files)
		{
			if (Total <= Target) { break; }
			if (IFileManager::Get().Delete(*File.Path, false, true, true)) { Total -= File.Size; }
		}
	}
}

FVoxelHorizonCache::FVoxelHorizonCache(const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed)
{
	Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("HorizonCache"));
	World = Root / WorldKey(Files, Palette, Seed);
}

FString FVoxelHorizonCache::PathOf(const FVoxelHorizonTileKey& Key, uint64 Edits) const
{
	return World / FString::Printf(TEXT("%d/%d_%d_%016llx.vht"), Key.Level, Key.X, Key.Z, Edits);
}

TOptional<FVoxelHorizonTileMesh> FVoxelHorizonCache::Load(const FVoxelHorizonTileKey& Key, uint64 Edits) const
{
	if (DiskCache.GetValueOnAnyThread() == 0) { return {}; }
	const FString Path = PathOf(Key, Edits);
	const int64 Size = IFileManager::Get().FileSize(*Path);
	if (Size <= 0 || Size > MaxFileBytes) { return {}; }
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path)) { return {}; }
	FMemoryReader Archive(Bytes);
	TOptional<FVoxelHorizonTileMesh> Mesh = Read(Archive, Key);
	if (!Mesh) { IFileManager::Get().Delete(*Path, false, true, true); }
	// Read files look new, so trimming takes the least recently used first.
	else { IFileManager::Get().SetTimeStamp(*Path, FDateTime::UtcNow()); }
	return Mesh;
}

void FVoxelHorizonCache::Save(const FVoxelHorizonTileMesh& Mesh, uint64 Edits) const
{
	if (DiskCache.GetValueOnAnyThread() == 0) { return; }
	TArray<uint8> Bytes;
	FMemoryWriter Archive(Bytes);
	Write(Archive, Mesh);
	// Written aside, then moved in place: a reader never sees half a file, and two writers of one tile write the same.
	const FString Path = PathOf(Mesh.Key, Edits);
	const FString Temporary = Path + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	if (FFileHelper::SaveArrayToFile(Bytes, *Temporary)) { IFileManager::Get().Move(*Path, *Temporary, true, true, false, true); }
	IFileManager::Get().Delete(*Temporary, false, true, true);
}

void FVoxelHorizonCache::Trim() const
{
	int64 Total = 0;
	TArray<FCachedFile> Files = ListFiles(Root, Total);
	const int64 Limit = int64(FMath::Max(DiskCacheMiB.GetValueOnAnyThread(), 64)) * 1024 * 1024;
	if (Total <= Limit) { return; }
	// Other worlds' folders (other code, content or seeds) first, then the least recently used.
	DeleteOldest(Files, World / TEXT(""), Total, Limit * 3 / 4);
}
