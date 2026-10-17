#include "Horizon/Cache/VoxelHorizonCache.h"

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "voxeltech_bridge.h"

namespace
{
	constexpr uint32 Magic = 0x48435456;
	constexpr uint32 Version = 7;
	constexpr int64 MaxDiskBytes = 512ll * 1024 * 1024;
	constexpr int64 MaxPayloadBytes = 8ll * 1024 * 1024;
	constexpr int32 MaxFiles = 4096;
	TAutoConsoleVariable<int32> DiskCache(TEXT("voxel.Horizon.DiskCache"), 1, TEXT("Reuse versioned horizon tiles on disk. Zero measures generation without disk cache."));

	FString Digest(const TArray<uint8>& Data)
	{
		FSHAHash Hash;
		FSHA1::HashBuffer(Data.GetData(), Data.Num(), Hash.Hash);
		return Hash.ToString();
	}

	FString WorldKey(TArray<FDefinitionFileType> Files, TArray<FBlockPaletteType> Palette, uint64 Seed)
	{
		Files.Sort([](const auto& A, const auto& B) { return A.Path.Compare(B.Path, ESearchCase::CaseSensitive) < 0; });
		Palette.Sort([](const auto& A, const auto& B) { return A.Number < B.Number; });
		TArray<uint8> Bytes;
		FMemoryWriter Archive(Bytes);
		uint32 Format = Version;
		// The code that makes the tiles, hashed when the bridge is built: a generator change starts a fresh folder.
		uint64 Generator = vt_horizon_generator_hash();
		int32 FileCount = Files.Num(), PaletteCount = Palette.Num();
		Archive << Format << Generator << Seed << FileCount << PaletteCount;
		for (auto& File : Files) { Archive << File.Path << File.Text; }
		for (auto& Entry : Palette) { Archive << Entry.Number << Entry.Variant; }
		return Digest(Bytes);
	}

	bool ArchiveCount(FArchive& Archive, int32& Count, int32 Stride)
	{
		Archive << Count;
		if (!Archive.IsLoading()) { return !Archive.IsError(); }
		const int64 Remaining = Archive.TotalSize() - Archive.Tell();
		if (Count < 0 || Count > MaxPayloadBytes / Stride || static_cast<int64>(Count) * Stride > Remaining)
		{
			Archive.SetError();
			return false;
		}
		return !Archive.IsError();
	}

	template<typename T, typename F>
	void ArchiveArray(FArchive& Archive, TArray<T>& Values, int32 Stride, F Serialize)
	{
		int32 Count = Values.Num();
		if (!ArchiveCount(Archive, Count, Stride)) { return; }
		if (Archive.IsLoading()) { Values.SetNumUninitialized(Count); }
		for (auto& Value : Values) { Serialize(Archive, Value); }
	}

	void ArchiveMesh(FArchive& Archive, FVoxelHorizonMesh& Mesh)
	{
		ArchiveArray(Archive, Mesh.Vertices, 32, [](FArchive& Ar, FVoxelHorizonVertex& Vertex)
		{
			Ar << Vertex.Position << Vertex.Tangent.Vector.Packed << Vertex.Normal.Vector.Packed << Vertex.UV << Vertex.Color;
		});
		ArchiveArray(Archive, Mesh.Triangles, 4, [](FArchive& Ar, uint32& Index) { Ar << Index; });
	}

	bool ValidMesh(const FVoxelHorizonMesh& Mesh)
	{
		if (Mesh.Triangles.Num() % 3 != 0) { return false; }
		if (Mesh.Vertices.ContainsByPredicate([](const auto& Vertex) { return Vertex.Position.ContainsNaN() || Vertex.UV.ContainsNaN(); })) { return false; }
		return !Mesh.Triangles.ContainsByPredicate([Count = Mesh.Vertices.Num()](uint32 Index) { return Index >= static_cast<uint32>(Count); });
	}

	void ArchiveSurface(FArchive& Ar, FVoxelHorizonSurface& Surface)
	{
		ArchiveArray(Ar, Surface.Heights, 4, [](FArchive& A, float& Value) { A << Value; });
		Ar << Surface.HeightBounds << Surface.CoarseningError << Surface.bShoreline << Surface.bCanMorph;
	}

	bool ValidSurface(const FVoxelHorizonSurface& Surface)
	{
		if (Surface.Heights.Num() != FVoxelHorizonSurface::Side * FVoxelHorizonSurface::Side) { return false; }
		if (Surface.HeightBounds.ContainsNaN() || !FMath::IsFinite(Surface.CoarseningError)) { return false; }
		return Surface.HeightBounds.X <= Surface.HeightBounds.Y;
	}

	bool ValidTile(const FVoxelHorizonMeshes& Meshes)
	{
		if (!ValidSurface(Meshes.Surface)) { return false; }
		if (Meshes.Surface.Heights.ContainsByPredicate([](float Value) { return !FMath::IsFinite(Value); })) { return false; }
		return ValidMesh(Meshes.Solid) && ValidMesh(Meshes.Water);
	}

	bool Decode(const TArray<uint8>& Bytes, FVoxelHorizonMeshes& Meshes)
	{
		FMemoryReader Archive(Bytes);
		uint32 Header = 0, Format = 0;
		Archive << Header << Format;
		if (Header != Magic || Format != Version) { return false; }
		ArchiveMesh(Archive, Meshes.Solid);
		ArchiveMesh(Archive, Meshes.Water);
		ArchiveSurface(Archive, Meshes.Surface);
		if (Archive.IsError() || !Archive.AtEnd()) { return false; }
		return ValidTile(Meshes);
	}

	TArray<uint8> Encode(const FVoxelHorizonMeshes& Meshes)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Archive(Bytes);
		uint32 Header = Magic, Format = Version;
		Archive << Header << Format;
		// The writer only reads these arrays; it never changes the source tile.
		ArchiveMesh(Archive, const_cast<FVoxelHorizonMesh&>(Meshes.Solid));
		ArchiveMesh(Archive, const_cast<FVoxelHorizonMesh&>(Meshes.Water));
		ArchiveSurface(Archive, const_cast<FVoxelHorizonSurface&>(Meshes.Surface));
		return Bytes;
	}

	bool ReadPayload(const FString& Path, TArray<uint8>& Bytes)
	{
		const int64 Size = IFileManager::Get().FileSize(*Path);
		if (Size < 8 || Size > MaxPayloadBytes) { return false; }
		return FFileHelper::LoadFileToArray(Bytes, *Path);
	}

	bool WritePayload(const FString& Path, const TArray<uint8>& Bytes)
	{
		const FString Temporary = Path + TEXT(".tmp.") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const bool Saved = FFileHelper::SaveArrayToFile(Bytes, *Temporary);
		const bool Moved = Saved && IFileManager::Get().Move(*Path, *Temporary, true, true);
		IFileManager::Get().Delete(*Temporary, false, true);
		return Moved;
	}
}

FVoxelHorizonCache::FVoxelHorizonCache(const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed)
{
	Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("HorizonCache"));
	World = Root / WorldKey(Files, Palette, Seed);
	IFileManager::Get().MakeDirectory(*World, true);
	FSystemWideCriticalSection Turn(TEXT("VoxelTechHorizonDiskCache"), FTimespan::FromMilliseconds(250));
	if (Turn.IsValid()) { Index(); MakeRoom(0); }
}

FVoxelHorizonCache::~FVoxelHorizonCache()
{
	if (!bDiscard) { return; }
	Async(EAsyncExecution::ThreadPool, [Folder = World]() { IFileManager::Get().DeleteDirectory(*Folder, false, true); });
}

void FVoxelHorizonCache::Index()
{
	Entries.Reset();
	DiskBytes = 0;
	TArray<FString> Orphans;
	IFileManager::Get().IterateDirectoryStatRecursively(*Root, [this, &Orphans](const TCHAR* Filename, const FFileStatData& Stat)
	{
		if (Stat.bIsDirectory || Stat.FileSize < 0) { return true; }
		const FString Path(Filename);
		if (Path.Contains(TEXT(".vth.tmp."))) { Orphans.Add(Path); return true; }
		if (FPaths::GetExtension(Path) != TEXT("vth")) { return true; }
		Entries.Add(Path, {Stat.FileSize, Stat.ModificationTime});
		DiskBytes += Stat.FileSize;
		return true;
	});
	for (const auto& Path : Orphans) { IFileManager::Get().Delete(*Path, false, true); }
}

FString FVoxelHorizonCache::Key(const FIntVector& Tile, const TArray<FVoxelHorizonStrip>& Strips, const TArray<float>& ParentHeights) const
{
	TArray<uint8> Bytes;
	FMemoryWriter Archive(Bytes);
	int32 X = Tile.X, Y = Tile.Y, Level = Tile.Z, Count = Strips.Num();
	Archive << X << Y << Level << Count;
	for (float Height : ParentHeights) { Archive << Height; }
	for (FVoxelHorizonStrip Strip : Strips)
	{
		Archive << Strip.Block.X << Strip.Block.Y << Strip.Level;
		for (uint16& Block : Strip.Blocks) { Archive << Block; }
	}
	return World / (Digest(Bytes) + TEXT(".vth"));
}

bool FVoxelHorizonCache::Load(const FString& Key, FVoxelHorizonMeshes& Meshes)
{
	if (!DiskCache.GetValueOnAnyThread()) { return false; }
	FScopeLock Lock(&Guard);
	TArray<uint8> Bytes;
	if (!ReadPayload(Key, Bytes)) { ++Misses; return false; }
	FVoxelHorizonMeshes Loaded;
	if (!Decode(Bytes, Loaded)) { ++Misses; return false; }
	Touch(Key, Bytes.Num());
	Meshes = MoveTemp(Loaded);
	++Hits;
	return true;
}

void FVoxelHorizonCache::Store(const FString& Key, const FVoxelHorizonMeshes& Meshes)
{
	if (!DiskCache.GetValueOnAnyThread()) { return; }
	StorePayload(Key, Encode(Meshes));
}

void FVoxelHorizonCache::StorePayload(const FString& Key, const TArray<uint8>& Bytes)
{
	if (Bytes.Num() > MaxPayloadBytes) { return; }
	FScopeLock Lock(&Guard);
	FSystemWideCriticalSection Turn(TEXT("VoxelTechHorizonDiskCache"), FTimespan::FromMilliseconds(250));
	if (!Turn.IsValid()) { return; }
	Index();
	if (!Remove(Key) || !MakeRoom(Bytes.Num())) { return; }
	if (!WritePayload(Key, Bytes)) { return; }
	Touch(Key, Bytes.Num());
}

bool FVoxelHorizonCache::Remove(const FString& Path)
{
	const FEntry* Existing = Entries.Find(Path);
	if (!Existing) { return true; }
	if (!IFileManager::Get().Delete(*Path, false, true)) { return false; }
	DiskBytes -= Existing->Bytes;
	Entries.Remove(Path);
	return true;
}

void FVoxelHorizonCache::Touch(const FString& Path, int64 Bytes)
{
	IFileManager::Get().SetTimeStamp(*Path, FDateTime::UtcNow());
	FEntry* Existing = Entries.Find(Path);
	if (Existing) { Existing->Used = FDateTime::UtcNow(); return; }
	Entries.Add(Path, {Bytes, FDateTime::UtcNow()});
	DiskBytes += Bytes;
}

FString FVoxelHorizonCache::Oldest() const
{
	FString Path;
	FDateTime OldestTime = FDateTime::MaxValue();
	for (const auto& Entry : Entries)
	{
		if (Entry.Value.Used >= OldestTime) { continue; }
		OldestTime = Entry.Value.Used;
		Path = Entry.Key;
	}
	return Path;
}

bool FVoxelHorizonCache::MakeRoom(int64 Bytes)
{
	while (DiskBytes + Bytes > MaxDiskBytes || Entries.Num() >= MaxFiles)
	{
		const FString Path = Oldest();
		if (!IFileManager::Get().Delete(*Path, false, true)) { return false; }
		DiskBytes -= Entries.FindChecked(Path).Bytes;
		Entries.Remove(Path);
	}
	return true;
}

FString FVoxelHorizonCache::Stats() const
{
	FScopeLock Lock(&Guard);
	return FString::Printf(TEXT("%lld hits, %lld misses, %d files, %.2f MiB on disk"), Hits, Misses, Entries.Num(), DiskBytes / 1048576.0);
}
