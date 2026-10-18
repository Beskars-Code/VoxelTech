#include "Horizon/VoxelHorizonCore.h"

#include "Bridge/VoxelBridgeConversions.h"
#include "Horizon/Cache/VoxelHorizonCache.h"
#include "Horizon/Cache/VoxelHorizonCodec.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Misc/ScopeExit.h"

/** Retained by the immutable snapshot, including aliasing render-resource owners. */
class FVoxelHorizonFacePayload
{
public:
	FVoxelHorizonFacePayload(TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> InMemory, int64 InBytes)
		: Memory(MoveTemp(InMemory)), Bytes(InBytes) { Memory->AddStorage(Bytes); }
	~FVoxelHorizonFacePayload() { Memory->RemoveStorage(Bytes); }
	FVoxelHorizonFacePayload(const FVoxelHorizonFacePayload&) = delete;
	FVoxelHorizonFacePayload& operator=(const FVoxelHorizonFacePayload&) = delete;

private:
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory;
	int64 Bytes;
};

namespace
{
	constexpr uint64 MaxRunsPerRecord = (VoxelHorizonCodec::MaxPayloadBytes - 2048) / sizeof(FVoxelHorizonBlockRun);
	constexpr uint64 MaxFacesPerRecord = (VoxelHorizonCodec::MaxPayloadBytes - 2048) / sizeof(FVoxelHorizonFace);
	bool IsCancelled(const void* Context) { return static_cast<const TAtomic<bool>*>(Context)->Load(); }

	VtHorizonVolumeView View(const FVoxelHorizonVolume& Volume)
	{
		static_assert(sizeof(VtHorizonRun) == sizeof(FVoxelHorizonBlockRun));
		static_assert(alignof(VtHorizonRun) == alignof(FVoxelHorizonBlockRun));
		static_assert(offsetof(VtHorizonRun, reserved) == offsetof(FVoxelHorizonBlockRun, Reserved));
		const auto& Context = Volume.GetContext();
		const auto& Data = Volume.GetData();
		return {Context.Tile.X, Context.Tile.Y, static_cast<uint32>(Context.Tile.Z), Context.Height,
			static_cast<uint32>(Context.Provenance), Data.ColumnOffsets.GetData(),
			reinterpret_cast<const VtHorizonRun*>(Data.Runs.GetData()), static_cast<size_t>(Data.Runs.Num())};
	}

	TArray<VtHorizonEditedSection> SectionViews(const FVoxelHorizonSourceInput& Input)
	{
		static_assert(sizeof(VtHorizonEditedFacing) == sizeof(FVoxelHorizonEditedFacing));
		static_assert(sizeof(VtHorizonEditedPart) == sizeof(FVoxelHorizonEditedPart));
		TArray<VtHorizonEditedSection> Views;
		Views.Reserve(Input.Sections.Num());
		for (const auto& Section : Input.Sections)
		{
			Views.Add({Section->Chunk.X, Section->Chunk.Y, Section->Level, Section->Blocks.GetData(),
				reinterpret_cast<const VtHorizonEditedFacing*>(Section->Facings.GetData()), static_cast<size_t>(Section->Facings.Num()),
				reinterpret_cast<const VtHorizonEditedPart*>(Section->Parts.GetData()), static_cast<size_t>(Section->Parts.Num())});
		}
		return Views;
	}

	bool ValidDependencies(const FVoxelHorizonSourceInput& Input)
	{
		if (Input.Tile.Z < 0 || Input.Tile.Z > 13) { return false; }
		int32 Children = 0;
		for (const auto& Child : Input.Children) { Children += Child.IsValid(); }
		return Children == 0 || Children == 4;
	}

	bool ValidWork(const FVoxelHorizonSourceInput& Input)
	{
		if (!Input.Work.IsValid()) { return false; }
		const uint64 Limit = FMath::Min(Input.MaxRuns, MaxRunsPerRecord);
		const uint64 SourceBytes = sizeof(FVoxelHorizonVolume) + Limit * sizeof(FVoxelHorizonBlockRun);
		return Limit >= 225 && Input.Work->Bytes() >= static_cast<int64>(SourceBytes * 2);
	}

	TStaticArray<VtHorizonVolumeView, 4> ChildViews(const FVoxelHorizonSourceInput& Input)
	{
		TStaticArray<VtHorizonVolumeView, 4> Children{};
		if (!Input.Children[0].IsValid()) { return Children; }
		for (int32 Index = 0; Index < 4; ++Index) { Children[Index] = View(*Input.Children[Index]); }
		return Children;
	}

	FVoxelHorizonVolumePtr CopyVolume(const VtHorizonVolumeView& Raw, const FVoxelHorizonVolumeContext& Expected,
		TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, FString& Error)
	{
		if (Raw.tile_x != Expected.Tile.X || Raw.tile_z != Expected.Tile.Y || Raw.level != static_cast<uint32>(Expected.Tile.Z))
		{
			Error = TEXT("Horizon source returned a different tile."); return {};
		}
		if (Raw.height != Expected.Height || Raw.provenance > 3) { Error = TEXT("Invalid horizon source metadata."); return {}; }
		FVoxelHorizonVolumeData Data;
		FMemory::Memcpy(Data.ColumnOffsets.GetData(), Raw.column_offsets, sizeof(uint32) * 226);
		Data.Runs.Reserve(static_cast<int32>(Raw.run_count));
		Data.Runs.Append(reinterpret_cast<const FVoxelHorizonBlockRun*>(Raw.runs), static_cast<int32>(Raw.run_count));
		auto Context = Expected;
		Context.Provenance = static_cast<EVoxelHorizonProvenance>(Raw.provenance);
		return FVoxelHorizonVolume::Create(Context, MoveTemp(Data), MoveTemp(Memory), Error);
	}

	FVoxelHorizonGrid Grid(const FVoxelHorizonVolume& Volume, int32 Border)
	{
		const FIntVector Tile = Volume.GetContext().Tile;
		const float Stride = static_cast<float>(1 << Tile.Z), Span = Stride * 15;
		const FVector2f Origin(static_cast<float>(Tile.X) * Span, static_cast<float>(Tile.Y) * Span);
		return {Stride, FVector2f(FMath::Clamp(-Border - Origin.X, 0.f, Span), FMath::Clamp(-Border - Origin.Y, 0.f, Span)),
			FVector2f(FMath::Clamp(Border - Origin.X, 0.f, Span), FMath::Clamp(Border - Origin.Y, 0.f, Span))};
	}

	bool ClippedSpan(uint32 Start, uint32 Length, float Stride, float Low, float High)
	{
		return FMath::Min((Start + Length) * Stride, High) > FMath::Max(Start * Stride, Low);
	}

	bool HasArea(const FVoxelHorizonFace& Face, const FVoxelHorizonGrid& Grid)
	{
		const uint32 X = Face.Origin & 255, Z = (Face.Origin >> 8) & 255;
		const uint32 Direction = (Face.Origin >> 16) & 255, U = Face.Extent & 65535, V = Face.Extent >> 16;
		if (Direction < 2) { return V > 0 && ClippedSpan(Z, U, Grid.CellStrideBlocks, Grid.ClipMinXZBlocks.Y, Grid.ClipMaxXZBlocks.Y); }
		if (Direction < 4) { return ClippedSpan(X, U, Grid.CellStrideBlocks, Grid.ClipMinXZBlocks.X, Grid.ClipMaxXZBlocks.X)
			&& ClippedSpan(Z, V, Grid.CellStrideBlocks, Grid.ClipMinXZBlocks.Y, Grid.ClipMaxXZBlocks.Y); }
		return V > 0 && ClippedSpan(X, U, Grid.CellStrideBlocks, Grid.ClipMinXZBlocks.X, Grid.ClipMaxXZBlocks.X);
	}

	FVoxelHorizonMesh CopyFaces(const VtHorizonFace* Faces, size_t Count, const FVoxelHorizonGrid& Grid)
	{
		static_assert(sizeof(VtHorizonFace) == sizeof(FVoxelHorizonFace));
		static_assert(alignof(VtHorizonFace) == alignof(FVoxelHorizonFace));
		FVoxelHorizonMesh Mesh;
		Mesh.Faces.Reserve(static_cast<int32>(Count));
		for (size_t Index = 0; Index < Count; ++Index)
		{
			const auto& Raw = Faces[Index];
			const FVoxelHorizonFace Face{Raw.origin, Raw.extent, Raw.height_and_tile, Raw.color};
			if (HasArea(Face, Grid)) { Mesh.Faces.Add(Face); }
		}
		return Mesh;
	}

	bool ValidCounts(const VtHorizonOwnedFaces& Faces, uint64 Limit)
	{
		if (Faces.solid_count > Limit || Faces.cutout_count > Limit || Faces.water_count > Limit) { return false; }
		return Faces.solid_count + Faces.cutout_count + Faces.water_count <= Limit;
	}
}

int64 FVoxelHorizonMesh::Bytes() const { return Faces.GetAllocatedSize(); }

FVoxelHorizonMeshes& FVoxelHorizonMeshes::operator=(FVoxelHorizonMeshes&& Other)
{
	if (this == &Other) { return *this; }
	Swap(Solid, Other.Solid);
	Swap(Cutout, Other.Cutout);
	Swap(Water, Other.Water);
	Swap(Surface, Other.Surface);
	Swap(Grid, Other.Grid);
	Swap(Payload, Other.Payload);
	return *this;
}

int64 FVoxelHorizonMeshes::PayloadBytes() const
{
	const int64 GPU = int64(Solid.Faces.Num() + Cutout.Faces.Num() + Water.Faces.Num()) * sizeof(FVoxelHorizonFace);
	// Retain the existing conservative per-tile allowance alongside CPU and requested GPU face storage.
	return Bytes() + GPU + 8192;
}

TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> FVoxelHorizonCore::Create(
	const TArray<FDefinitionFileType>& Files, const TArray<FBlockPaletteType>& Palette,
	const FVoxelTerrainCore& Surface, uint64 Seed, TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, FString& Error)
{
	FVoxelBridgeStrings Strings;
	TArray<VtDefinitionFile> RawFiles;
	TArray<VtPaletteEntry> RawPalette;
	for (const auto& File : Files) { RawFiles.Add({Strings.Add(File.Path), Strings.Add(File.Text)}); }
	for (const auto& Entry : Palette) { RawPalette.Add({Entry.Number, Strings.Add(Entry.Variant)}); }
	char* RawError = nullptr;
	VtHorizon* Horizon = vt_horizon_new(Surface.Terrain, RawFiles.GetData(), RawFiles.Num(), RawPalette.GetData(), RawPalette.Num(), Seed, &RawError);
	if (!Horizon) { Error = UTF8_TO_TCHAR(RawError); vt_free_error(RawError); return nullptr; }
	const VtHorizonInfo Info = vt_horizon_info(Horizon);
	if (Info.height <= 0 || Info.height > MAX_uint16)
	{
		Error = TEXT("Horizon height must fit the packed face format.");
		vt_horizon_free(Horizon);
		return nullptr;
	}
	return MakeShareable(new FVoxelHorizonCore(Horizon, Info.half_size, Info.height,
		MakeShared<FVoxelHorizonCache, ESPMode::ThreadSafe>(Files, Palette, Seed, Info.height), MoveTemp(Memory)));
}

FVoxelHorizonCore::FVoxelHorizonCore(VtHorizon* InHorizon, int32 InHalfSize, int32 InHeight,
	TSharedRef<FVoxelHorizonCache, ESPMode::ThreadSafe> InCache, TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> InMemory)
	: Horizon(InHorizon), Cache(MoveTemp(InCache)), Memory(MoveTemp(InMemory)),
	  WorldHalfSize(InHalfSize), WorldHeight(InHeight) {}

FVoxelHorizonCore::~FVoxelHorizonCore() { vt_horizon_free(Horizon); }
FString FVoxelHorizonCore::CacheStats() const { return Cache->Stats(); }
void FVoxelHorizonCore::DiscardCache() { Cache->Discard(); }
int64 FVoxelHorizonCore::ChargedBytes() const { return Memory->Bytes(); }
uint64 FVoxelHorizonCore::RustWorkBytes(uint64 MaxRuns, uint64 MaxFaces, uint64 Sections) const
{
	return vt_horizon_rust_work_bytes(Horizon, MaxRuns, MaxFaces, Sections);
}
FSHAHash FVoxelHorizonCore::BaseInputKey(const FVoxelHorizonSourceInput& Input) const { return Cache->BaseInputKey(Input); }
FSHAHash FVoxelHorizonCore::SourceFingerprint(const FVoxelHorizonSourceInput& Input) const { return Cache->SourceFingerprint(Input); }

TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> FVoxelHorizonCore::ReserveWork(int64 Bytes, int64 Limit) const
{
	return Memory->TryReserve(Bytes, Limit);
}

FVoxelHorizonVolumePtr FVoxelHorizonCore::LoadSource(const FVoxelHorizonSourceInput& Input, FSHAHash& Fingerprint) const
{
	const uint64 Limit = FMath::Min(Input.MaxRuns, MaxRunsPerRecord);
	auto Cached = Cache->LoadSource(BaseInputKey(Input), Input.Tile, Limit, Memory, Fingerprint);
	if (!Cached.IsValid()) { return {}; }
	if (Input.Children[0].IsValid() && Fingerprint != SourceFingerprint(Input)) { return {}; }
	Input.Work->Consume(Cached->Bytes());
	return Cached;
}

FVoxelHorizonVolumePtr FVoxelHorizonCore::BuildSource(const FVoxelHorizonSourceInput& Input, const TAtomic<bool>& Cancelled,
	FSHAHash& Fingerprint, FString& Error) const
{
	Error.Reset();
	if (Cancelled.Load()) { return {}; }
	if (!ValidDependencies(Input)) { Error = TEXT("Invalid horizon source tile or child set."); return {}; }
	if (!ValidWork(Input)) { Error = TEXT("Horizon source needs a bounded work reservation."); return {}; }
	auto Cached = LoadSource(Input, Fingerprint);
	if (Cached.IsValid()) { return Cached; }
	Fingerprint = SourceFingerprint(Input);
	return GenerateSource(Input, Cancelled, Error);
}

FVoxelHorizonVolumePtr FVoxelHorizonCore::GenerateSource(const FVoxelHorizonSourceInput& Input, const TAtomic<bool>& Cancelled, FString& Error) const
{
	const auto Sections = SectionViews(Input);
	const auto Children = ChildViews(Input);
	const bool HasChildren = Input.Children[0].IsValid();
	const VtHorizonSourceRequest Request{Input.Tile.X, Input.Tile.Y, static_cast<uint32>(Input.Tile.Z), Sections.GetData(),
		static_cast<size_t>(Sections.Num()), HasChildren ? Children.GetData() : nullptr, static_cast<size_t>(FMath::Min(Input.MaxRuns, MaxRunsPerRecord))};
	VtHorizonOwnedVolume Raw{};
	if (!vt_horizon_build_source(Horizon, &Request, IsCancelled, &Cancelled, &Raw)) { Error = TEXT("Horizon source cancelled, invalid or over its run limit."); return {}; }
	ON_SCOPE_EXIT { vt_horizon_free_volume(Raw); };
	if (Raw.volume.run_count > Request.max_runs) { Error = TEXT("Horizon source exceeded its run limit."); return {}; }
	const FVoxelHorizonVolumeContext Context{Cache->WorldIdentity(), Input.Tile, static_cast<uint32>(WorldHeight)};
	auto Volume = CopyVolume(Raw.volume, Context, Memory, Error);
	if (Volume.IsValid()) { Input.Work->Consume(Volume->Bytes()); }
	return Volume;
}

TOptional<FVoxelHorizonMeshes> FVoxelHorizonCore::Mesh(const FVoxelHorizonVolume& Volume, uint64 MaxFaces,
	const TAtomic<bool>& Cancelled, TSharedRef<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work, FString& Error) const
{
	Error.Reset();
	if (Cancelled.Load()) { return {}; }
	const FString Key = Cache->FaceKey(Volume.GetIdentity());
	const uint64 Limit = FMath::Min(MaxFaces, MaxFacesPerRecord);
	FVoxelHorizonMeshes Cached;
	TOptional<FVoxelHorizonMeshes> Result;
	if (Cache->LoadFaces(Key, Cached, Limit)) { Result = MoveTemp(Cached); }
	else
	{
		Result = GenerateMesh(Volume, Limit, Cancelled, Error);
		if (!Result.IsSet()) { return {}; }
		if (Cancelled.Load()) { return {}; }
		Cache->StoreFaces(Key, *Result);
	}
	if (!ChargeMeshes(*Result, Work, Error)) { return {}; }
	return Result;
}

bool FVoxelHorizonCore::ChargeMeshes(FVoxelHorizonMeshes& Meshes,
	const TSharedRef<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe>& Work, FString& Error) const
{
	const int64 Bytes = Meshes.PayloadBytes();
	if (Work->Bytes() < Bytes) { Error = TEXT("Horizon face payload exceeded its work reservation."); return false; }
	Meshes.Payload = MakeShared<FVoxelHorizonFacePayload, ESPMode::ThreadSafe>(Memory, Bytes);
	// Transfer only after the immutable payload is charged. Concurrent reads can overcount, never undercount.
	Work->Consume(Bytes);
	return true;
}

TOptional<FVoxelHorizonMeshes> FVoxelHorizonCore::GenerateMesh(const FVoxelHorizonVolume& Volume, uint64 MaxFaces,
	const TAtomic<bool>& Cancelled, FString& Error) const
{
	const VtHorizonMeshRequest Request{View(Volume), static_cast<size_t>(MaxFaces)};
	VtHorizonOwnedFaces Raw{};
	static_assert(sizeof(VtHorizonOwnedFaces) == 72);
	static_assert(alignof(VtHorizonOwnedFaces) == 8);
	static_assert(offsetof(VtHorizonOwnedFaces, min_height) == 48);
	static_assert(offsetof(VtHorizonOwnedFaces, max_height) == 52);
	static_assert(offsetof(VtHorizonOwnedFaces, coarsening_error) == 56);
	static_assert(offsetof(VtHorizonOwnedFaces, flags) == 60);
	static_assert(offsetof(VtHorizonOwnedFaces, owner) == 64);
	if (!vt_horizon_mesh_volume(Horizon, &Request, IsCancelled, &Cancelled, &Raw)) { Error = TEXT("Horizon faces cancelled, invalid or over their limit."); return {}; }
	ON_SCOPE_EXIT { vt_horizon_free_faces(Raw); };
	if (!ValidCounts(Raw, MaxFaces)) { Error = TEXT("Horizon face count exceeded its limit."); return {}; }
	FVoxelHorizonMeshes Meshes;
	Meshes.Grid = Grid(Volume, WorldHalfSize);
	Meshes.Solid = CopyFaces(Raw.solid, Raw.solid_count, Meshes.Grid);
	Meshes.Cutout = CopyFaces(Raw.cutout, Raw.cutout_count, Meshes.Grid);
	Meshes.Water = CopyFaces(Raw.water, Raw.water_count, Meshes.Grid);
	Meshes.Surface.HeightBounds = FVector2f(Raw.min_height, Raw.max_height);
	Meshes.Surface.CoarseningError = Raw.coarsening_error;
	Meshes.Surface.bShoreline = (Raw.flags & 1) != 0;
	Meshes.Surface.bUniformWater = (Raw.flags & 4) != 0;
	return MoveTemp(Meshes);
}

void FVoxelHorizonCore::CommitSource(const FSHAHash& BaseKey, const FSHAHash& Fingerprint, FVoxelHorizonVolumePtr Volume,
	TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> Work)
{
	Cache->QueueStoreSource(BaseKey, Fingerprint, MoveTemp(Volume), MoveTemp(Work));
}
