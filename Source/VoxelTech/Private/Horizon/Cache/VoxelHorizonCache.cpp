#include "Horizon/Cache/VoxelHorizonCache.h"

#include "Async/Async.h"
#include "Horizon/Cache/VoxelHorizonCodec.h"
#include "Misc/ScopeExit.h"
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
	constexpr uint32 Version = VoxelHorizonCodec::Version;
	constexpr int64 MaxDiskBytes = 512ll * 1024 * 1024;
	constexpr int64 MaxPayloadBytes = VoxelHorizonCodec::MaxPayloadBytes;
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

	void WriteSection(FArchive& Ar, const FVoxelHorizonEditedSection& Section)
	{
		int32 X = Section.Chunk.X, Z = Section.Chunk.Y, Level = Section.Level;
		Ar << X << Z << Level;
		FSHAHash Identity = Section.Identity;
		Ar.Serialize(Identity.Hash, sizeof(Identity.Hash));
	}
}

FVoxelHorizonCache::FVoxelHorizonCache(const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette, uint64 Seed, uint32 InHeight)
	: Height(InHeight)
{
	Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("HorizonCache"));
	const FString WorldHash = WorldKey(Files, Palette, Seed);
	Identity.FromString(WorldHash);
	World = Root / WorldHash;
	IFileManager::Get().MakeDirectory(*World, true);
	FSystemWideCriticalSection Turn(TEXT("VoxelTechHorizonDiskCache"), FTimespan::FromMilliseconds(250));
	if (Turn.IsValid()) { Index(); MakeRoom(0); }
}

FVoxelHorizonCache::~FVoxelHorizonCache()
{
	if (!bDiscard.Load()) { return; }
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

FSHAHash FVoxelHorizonCache::BaseInputKey(const FVoxelHorizonSourceInput& Input) const
{
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	FSHAHash WorldHash = Identity;
	Ar.Serialize(WorldHash.Hash, sizeof(WorldHash.Hash));
	FIntVector Tile = Input.Tile;
	Ar << Tile.X << Tile.Y << Tile.Z;
	auto Sections = Input.Sections;
	Sections.Sort([](const auto& A, const auto& B)
	{
		if (A->Chunk.X != B->Chunk.X) { return A->Chunk.X < B->Chunk.X; }
		if (A->Chunk.Y != B->Chunk.Y) { return A->Chunk.Y < B->Chunk.Y; }
		return A->Level < B->Level;
	});
	int32 Count = Sections.Num();
	Ar << Count;
	for (const auto& Section : Sections) { WriteSection(Ar, *Section); }
	return FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num());
}

FSHAHash FVoxelHorizonCache::SourceFingerprint(const FVoxelHorizonSourceInput& Input) const
{
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	FSHAHash Base = BaseInputKey(Input);
	Ar.Serialize(Base.Hash, sizeof(Base.Hash));
	for (const auto& Child : Input.Children)
	{
		FSHAHash ChildIdentity;
		if (Child.IsValid()) { ChildIdentity = Child->GetIdentity(); }
		Ar.Serialize(ChildIdentity.Hash, sizeof(ChildIdentity.Hash));
	}
	return FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num());
}

FString FVoxelHorizonCache::FaceKey(const FSHAHash& SourceIdentity) const
{
	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	FSHAHash Source = SourceIdentity;
	uint32 ClosedPerimeterVersion = 1;
	Ar.Serialize(Source.Hash, sizeof(Source.Hash));
	Ar << ClosedPerimeterVersion;
	return World / (Digest(Bytes) + TEXT("_f.vth"));
}

FVoxelHorizonVolumePtr FVoxelHorizonCache::LoadSource(const FSHAHash& Key, const FIntVector& Tile, uint64 MaxRuns,
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, FSHAHash& Fingerprint)
{
	if (!DiskCache.GetValueOnAnyThread()) { return {}; }
	FScopeLock Lock(&Guard);
	TArray<uint8> Bytes;
	const FString Path = World / (Key.ToString() + TEXT("_s.vth"));
	if (!ReadPayload(Path, Bytes)) { ++Misses; return {}; }
	FVoxelHorizonVolumeContext Context{Identity, Tile, Height};
	auto Volume = VoxelHorizonCodec::DecodeSource(Bytes, Context, MoveTemp(Memory), MaxRuns, Fingerprint);
	if (!Volume.IsValid()) { ++Misses; return {}; }
	Touch(Path, Bytes.Num());
	++Hits;
	return Volume;
}

bool FVoxelHorizonCache::LoadFaces(const FString& Key, FVoxelHorizonMeshes& Meshes, uint64 MaxFaces)
{
	if (!DiskCache.GetValueOnAnyThread()) { return false; }
	FScopeLock Lock(&Guard);
	TArray<uint8> Bytes;
	if (!ReadPayload(Key, Bytes)) { ++Misses; return false; }
	FVoxelHorizonMeshes Loaded;
	if (!VoxelHorizonCodec::DecodeFaces(Bytes, Loaded, MaxFaces)) { ++Misses; return false; }
	Touch(Key, Bytes.Num());
	Meshes = MoveTemp(Loaded);
	++Hits;
	return true;
}

void FVoxelHorizonCache::StoreFaces(const FString& Key, const FVoxelHorizonMeshes& Meshes)
{
	if (!DiskCache.GetValueOnAnyThread()) { return; }
	StorePayload(Key, VoxelHorizonCodec::EncodeFaces(Meshes));
}

uint64 FVoxelHorizonCache::BeginSourceWrite(const FString& Key)
{
	FScopeLock Lock(&Guard);
	if (bDiscard.Load()) { return 0; }
	if (SourceWrites.Num() >= MaxFiles && !SourceWrites.Contains(Key)) { return 0; }
	const uint64 Token = ++NextWriteToken;
	SourceWrites.Add(Key, Token);
	return Token;
}

void FVoxelHorizonCache::QueueStoreSource(const FSHAHash& Key, const FSHAHash& Fingerprint, FVoxelHorizonVolumePtr Volume,
	TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work)
{
	if (!DiskCache.GetValueOnAnyThread()) { return; }
	if (!Work.IsValid()) { return; }
	const FString Path = World / (Key.ToString() + TEXT("_s.vth"));
	const uint64 Token = BeginSourceWrite(Path);
	if (!Token) { return; }
	Async(EAsyncExecution::ThreadPool, [Self = AsShared(), Path, Fingerprint, Volume = MoveTemp(Volume), Work = MoveTemp(Work), Token]()
	{
		Self->StorePayload(Path, VoxelHorizonCodec::EncodeSource(*Volume, Fingerprint), Token);
	});
}

void FVoxelHorizonCache::StorePayload(const FString& Key, const TArray<uint8>& Bytes, uint64 Token)
{
	FScopeLock Lock(&Guard);
	ON_SCOPE_EXIT { if (Token && SourceWrites.FindRef(Key) == Token) { SourceWrites.Remove(Key); } };
	if (Bytes.Num() > MaxPayloadBytes) { return; }
	if (bDiscard.Load()) { return; }
	if (Token && SourceWrites.FindRef(Key) != Token) { return; }
	StoreLocked(Key, Bytes);
}

void FVoxelHorizonCache::StoreLocked(const FString& Key, const TArray<uint8>& Bytes)
{
	FSystemWideCriticalSection Turn(TEXT("VoxelTechHorizonDiskCache"), FTimespan::FromMilliseconds(250));
	if (!Turn.IsValid()) { return; }
	Index();
	TOptional<FEntry> Old;
	if (const FEntry* Existing = Entries.Find(Key))
	{
		Old = *Existing;
		Entries.Remove(Key);
		DiskBytes -= Old->Bytes;
	}
	bool Written = false;
	ON_SCOPE_EXIT
	{
		if (Written) { return; }
		if (Old.IsSet()) { Entries.Add(Key, *Old); DiskBytes += Old->Bytes; }
	};
	if (!MakeRoom(Bytes.Num()) || !WritePayload(Key, Bytes)) { return; }
	Written = true;
	Touch(Key, Bytes.Num());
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
