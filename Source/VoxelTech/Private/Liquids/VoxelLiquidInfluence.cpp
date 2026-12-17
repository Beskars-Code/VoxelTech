#include "Liquids/VoxelLiquidInfluence.h"

#include "Terrain/VoxelTerrainSubsystem.h"

namespace
{
	struct FFluidRead
	{
		const UVoxelTerrainSubsystem& Terrain;
		const FVoxelTerrainCore& Core;
		uint16 Family;
		bool bFallingOnly;

		float Amount(const FIntVector& Cell) const
		{
			const FVoxelFluid* Fluid = Core.Fluid(Terrain.BlockAt(Cell));
			if (!Fluid || Fluid->Family != Family) { return 0.f; }
			if (bFallingOnly && !Fluid->bFalling) { return 0.f; }
			return Fluid->Amount / 8.f;
		}

		float Reach(const FIntVector& Cell, const FIntVector& Direction, int32 Limit) const
		{
			float Filled = 0.f;
			for (int32 Step = 1; Step <= Limit; ++Step)
			{
				const float Fraction = Amount(Cell + Direction * Step);
				if (Fraction <= 0.f) { break; }
				Filled += Fraction;
			}
			return Filled;
		}

		float Width(const FIntVector& Cell, const FIntVector& Axis) const
		{
			return 1.f + Reach(Cell, Axis, 4) + Reach(Cell, Axis * -1, 4);
		}
	};
}

float FVoxelLiquidInfluence::Sample(const UVoxelTerrainSubsystem& Terrain, const FIntVector& Block, bool bImpact)
{
	const auto& Core = Terrain.GetCore();
	if (!Core) { return 0.f; }
	const FVoxelFluid* Fluid = Core->Fluid(Terrain.BlockAt(Block));
	if (!Fluid) { return 0.f; }
	const FFluidRead Read{Terrain, *Core, Fluid->Family, bImpact};
	const FIntVector At = Block + FIntVector(0, bImpact ? 1 : 0, 0);
	const float Area = Read.Width(At, FIntVector(1, 0, 0)) * Read.Width(At, FIntVector(0, 0, 1));
	const float Volume = Area * (1.f + Read.Reach(At, FIntVector(0, -1, 0), 8)) * Read.Amount(At);
	const float Falling = bImpact ? Area * (2.f + Read.Reach(At, FIntVector(0, 1, 0), 64)) / 96.f : 0.f;
	return FMath::Clamp(1.f - FMath::Exp2(-FMath::Max(Volume - 1.f, 0.f) / 64.f - Falling), 0.f, 1.f);
}
