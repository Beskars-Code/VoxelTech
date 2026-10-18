#pragma once

#include "Horizon/Volume/VoxelHorizonSource.h"

/** Game-thread accepted source snapshots. Mesh upload/retirement never publishes sources. */
class FVoxelHorizonSourceStore
{
public:
	FVoxelHorizonVolumePtr Find(const FSHAHash& BaseKey) const;
	TOptional<FSHAHash> Fingerprint(const FSHAHash& BaseKey) const;
	bool Publish(const FSHAHash& BaseKey, const FSHAHash& Fingerprint, FVoxelHorizonVolumePtr Volume);
	void Retain(const TSet<FSHAHash>& PinnedKeys);
	void Reset();

private:
	struct FSource
	{
		FVoxelHorizonVolumePtr Volume;
		FSHAHash Fingerprint;
	};
	TMap<FSHAHash, FSource> Sources;
};
