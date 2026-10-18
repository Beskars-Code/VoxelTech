#include "Horizon/Cache/VoxelHorizonSourceStore.h"

FVoxelHorizonVolumePtr FVoxelHorizonSourceStore::Find(const FSHAHash& BaseKey) const
{
	check(IsInGameThread());
	const FSource* Source = Sources.Find(BaseKey);
	return Source ? Source->Volume : FVoxelHorizonVolumePtr();
}

TOptional<FSHAHash> FVoxelHorizonSourceStore::Fingerprint(const FSHAHash& BaseKey) const
{
	check(IsInGameThread());
	const FSource* Source = Sources.Find(BaseKey);
	return Source ? TOptional<FSHAHash>(Source->Fingerprint) : TOptional<FSHAHash>();
}

bool FVoxelHorizonSourceStore::Publish(const FSHAHash& BaseKey, const FSHAHash& Fingerprint, FVoxelHorizonVolumePtr Volume)
{
	check(IsInGameThread());
	check(Volume.IsValid());
	FSource* Existing = Sources.Find(BaseKey);
	if (Existing && Existing->Volume->GetIdentity() == Volume->GetIdentity())
	{
		Existing->Fingerprint = Fingerprint;
		return false;
	}
	Sources.Add(BaseKey, FSource{MoveTemp(Volume), Fingerprint});
	return true;
}

void FVoxelHorizonSourceStore::Retain(const TSet<FSHAHash>& PinnedKeys)
{
	check(IsInGameThread());
	for (auto It = Sources.CreateIterator(); It; ++It)
	{
		if (!PinnedKeys.Contains(It.Key())) { It.RemoveCurrent(); }
	}
}

void FVoxelHorizonSourceStore::Reset()
{
	check(IsInGameThread());
	Sources.Reset();
}
