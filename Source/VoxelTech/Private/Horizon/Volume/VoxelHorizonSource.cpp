#include "Horizon/Volume/VoxelHorizonSource.h"

#include "Horizon/Volume/VoxelHorizonIdentity.h"

void FVoxelHorizonEditedSection::SealIdentity()
{
	FSHA1 Hash;
	VoxelHorizonIdentity::Scalar(Hash, uint32(1));
	VoxelHorizonIdentity::Scalar(Hash, static_cast<uint32>(Blocks.Num()));
	for (uint16 Block : Blocks) { VoxelHorizonIdentity::Scalar(Hash, Block); }
	VoxelHorizonIdentity::Scalar(Hash, static_cast<uint32>(Facings.Num()));
	for (const auto& Facing : Facings) { VoxelHorizonIdentity::Scalar(Hash, Facing.Cell); VoxelHorizonIdentity::Scalar(Hash, Facing.Facing); }
	VoxelHorizonIdentity::Scalar(Hash, static_cast<uint32>(Parts.Num()));
	for (const auto& Part : Parts) { VoxelHorizonIdentity::Scalar(Hash, Part.Cell); VoxelHorizonIdentity::Scalar(Hash, Part.Part); }
	Hash.Final();
	Hash.GetHash(Identity.Hash);
}
