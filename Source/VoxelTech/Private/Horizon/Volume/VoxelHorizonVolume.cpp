#include "Horizon/Volume/VoxelHorizonVolume.h"

#include "Misc/ScopeLock.h"
#include "Horizon/Volume/VoxelHorizonIdentity.h"

namespace
{
	bool ValidProvenance(const FVoxelHorizonVolumeContext& Context)
	{
		if (static_cast<uint8>(Context.Provenance) > static_cast<uint8>(EVoxelHorizonProvenance::ReducedChildrenWithBootstrap)) { return false; }
		return Context.Provenance != EVoxelHorizonProvenance::ExactLeaf || Context.Tile.Z == 0;
	}

	bool ValidContext(const FVoxelHorizonVolumeContext& Context)
	{
		return Context.Tile.Z >= 0 && Context.Tile.Z <= 13 && Context.Height > 0 && Context.Height <= MAX_uint16 && ValidProvenance(Context);
	}

	bool ValidRun(const FVoxelHorizonBlockRun& Run, uint32 Bottom, uint32 Height)
	{
		return Run.Bottom == Bottom && Run.Top > Run.Bottom && Run.Top <= Height && Run.Facing < 6 && Run.Reserved == 0;
	}

	bool ValidColumn(const FVoxelHorizonVolumeData& Data, uint32 Column, uint32 Height)
	{
		const uint32 Begin = Data.ColumnOffsets[Column];
		const uint32 End = Data.ColumnOffsets[Column + 1];
		if (Begin >= End || End > static_cast<uint32>(Data.Runs.Num())) { return false; }
		uint32 Bottom = 0;
		for (uint32 Index = Begin; Index < End; ++Index)
		{
			const FVoxelHorizonBlockRun& Run = Data.Runs[Index];
			if (!ValidRun(Run, Bottom, Height)) { return false; }
			Bottom = Run.Top;
		}
		return Bottom == Height;
	}

	bool Validate(const FVoxelHorizonVolumeContext& Context, const FVoxelHorizonVolumeData& Data, FString& Error)
	{
		if (!ValidContext(Context)) { Error = TEXT("Invalid horizon volume height or provenance."); return false; }
		if (Data.ColumnOffsets[0] != 0 || Data.ColumnOffsets[FVoxelHorizonVolumeData::Columns] != static_cast<uint32>(Data.Runs.Num()))
		{
			Error = TEXT("Horizon column offsets must cover the complete run array.");
			return false;
		}
		for (uint32 Column = 0; Column < FVoxelHorizonVolumeData::Columns; ++Column)
		{
			if (ValidColumn(Data, Column, Context.Height)) { continue; }
			Error = FString::Printf(TEXT("Horizon column %u must partition the world height with valid block runs."), Column);
			return false;
		}
		return true;
	}

	// Explicit little-endian scalars avoid native struct padding and platform byte order in source identities.

	FSHAHash ContentIdentity(const FVoxelHorizonVolumeContext& Context, const FVoxelHorizonVolumeData& Data)
	{
		FSHA1 Hash;
		VoxelHorizonIdentity::Scalar(Hash, uint32(0x56485456)); // VTHV
		VoxelHorizonIdentity::Scalar(Hash, uint32(1));
		Hash.Update(Context.WorldIdentity.Hash, sizeof(Context.WorldIdentity.Hash));
		VoxelHorizonIdentity::Scalar(Hash, Context.Tile.X);
		VoxelHorizonIdentity::Scalar(Hash, Context.Tile.Y);
		VoxelHorizonIdentity::Scalar(Hash, Context.Tile.Z);
		VoxelHorizonIdentity::Scalar(Hash, Context.Height);
		VoxelHorizonIdentity::Scalar(Hash, static_cast<uint8>(Context.Provenance));
		for (uint32 Offset : Data.ColumnOffsets) { VoxelHorizonIdentity::Scalar(Hash, Offset); }
		VoxelHorizonIdentity::Scalar(Hash, static_cast<uint32>(Data.Runs.Num()));
		for (const FVoxelHorizonBlockRun& Run : Data.Runs)
		{
			VoxelHorizonIdentity::Scalar(Hash, Run.Bottom);
			VoxelHorizonIdentity::Scalar(Hash, Run.Top);
			VoxelHorizonIdentity::Scalar(Hash, Run.Number);
			VoxelHorizonIdentity::Scalar(Hash, Run.Part);
			VoxelHorizonIdentity::Scalar(Hash, Run.Facing);
		}
		Hash.Final();
		FSHAHash Identity;
		Hash.GetHash(Identity.Hash);
		return Identity;
	}
}

TSharedPtr<const FVoxelHorizonVolume, ESPMode::ThreadSafe> FVoxelHorizonVolume::Create(
	FVoxelHorizonVolumeContext Context, FVoxelHorizonVolumeData Data,
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, FString& Error)
{
	Error.Reset();
	if (!Validate(Context, Data, Error)) { return {}; }
	return MakeShareable(new FVoxelHorizonVolume(MoveTemp(Context), MoveTemp(Data), MoveTemp(Memory)));
}

FVoxelHorizonVolume::FVoxelHorizonVolume(FVoxelHorizonVolumeContext InContext, FVoxelHorizonVolumeData InData,
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> InMemory)
	: Context(MoveTemp(InContext)), Data(MoveTemp(InData)), Identity(ContentIdentity(Context, Data)),
	  Memory(MoveTemp(InMemory)), StorageBytes(sizeof(FVoxelHorizonVolume) + Data.Runs.GetAllocatedSize())
{
	Memory->AddStorage(StorageBytes);
}

FVoxelHorizonVolume::~FVoxelHorizonVolume()
{
	Memory->RemoveStorage(StorageBytes);
}

TSharedPtr<FVoxelHorizonWorkReservation, ESPMode::ThreadSafe> FVoxelHorizonVolumeMemory::TryReserve(int64 Bytes, int64 Limit)
{
	if (Bytes <= 0 || Limit < Bytes) { return {}; }
	FScopeLock Lock(&Guard);
	if (TotalBytes.load(std::memory_order_relaxed) > Limit - Bytes) { return {}; }
	TotalBytes.fetch_add(Bytes, std::memory_order_relaxed);
	return MakeShareable(new FVoxelHorizonWorkReservation(AsShared(), Bytes));
}

void FVoxelHorizonVolumeMemory::AddStorage(int64 Bytes)
{
	TotalBytes.fetch_add(Bytes, std::memory_order_relaxed);
}

void FVoxelHorizonVolumeMemory::RemoveStorage(int64 Bytes)
{
	TotalBytes.fetch_sub(Bytes, std::memory_order_relaxed);
}

FVoxelHorizonWorkReservation::FVoxelHorizonWorkReservation(
	TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> InMemory, int64 Bytes)
	: Memory(MoveTemp(InMemory)), Remaining(Bytes) {}

FVoxelHorizonWorkReservation::~FVoxelHorizonWorkReservation() { Consume(MAX_int64); }

void FVoxelHorizonWorkReservation::Consume(int64 Bytes)
{
	FScopeLock Lock(&Memory->Guard);
	const int64 Used = FMath::Min(Remaining, FMath::Max(Bytes, int64(0)));
	Remaining -= Used;
	Memory->TotalBytes.fetch_sub(Used, std::memory_order_relaxed);
}

int64 FVoxelHorizonWorkReservation::Bytes() const
{
	FScopeLock Lock(&Memory->Guard);
	return Remaining;
}
