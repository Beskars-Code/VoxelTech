#pragma once

#include "Misc/SecureHash.h"
#include <type_traits>

namespace VoxelHorizonIdentity
{
	/** Source identities serialize semantic scalars in little-endian order, without native padding. */
	template <typename T>
	void Scalar(FSHA1& Hash, T Value)
	{
		using Unsigned = std::make_unsigned_t<T>;
		const Unsigned Bits = static_cast<Unsigned>(Value);
		uint8 Bytes[sizeof(T)];
		for (uint32 Index = 0; Index < sizeof(T); ++Index) { Bytes[Index] = static_cast<uint8>(Bits >> (Index * 8)); }
		Hash.Update(Bytes, sizeof(Bytes));
	}
}
