#pragma once

#include "Horizon/VoxelHorizonCore.h"

namespace VoxelHorizonCodec
{
	constexpr uint32 Version = 11;
	constexpr int64 MaxPayloadBytes = 8ll * 1024 * 1024;
	TArray<uint8> EncodeSource(const FVoxelHorizonVolume& Volume, const FSHAHash& Fingerprint);
	FVoxelHorizonVolumePtr DecodeSource(const TArray<uint8>& Bytes, const FVoxelHorizonVolumeContext& Expected,
		TSharedRef<FVoxelHorizonVolumeMemory, ESPMode::ThreadSafe> Memory, uint64 MaxRuns, FSHAHash& Fingerprint);
	TArray<uint8> EncodeFaces(const FVoxelHorizonMeshes& Meshes);
	bool DecodeFaces(const TArray<uint8>& Bytes, FVoxelHorizonMeshes& Meshes, uint64 MaxFaces);
}
