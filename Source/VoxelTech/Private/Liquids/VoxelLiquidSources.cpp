#include "Liquids/VoxelLiquidSources.h"

#include "Effects/VoxelEffectsCore.h"
#include "Liquids/VoxelLiquidInfluence.h"
#include "Terrain/VoxelTerrainSubsystem.h"

void FVoxelLiquidSources::SetColumn(const FIntPoint& Column, const TArray<FVoxelEffectSpot>& Spots)
{
	if (Spots.IsEmpty()) { Columns.Remove(Column); }
	else { Columns.Add(Column, Spots); }
	Pending.Add(Column);
}

void FVoxelLiquidSources::Clear(FVoxelEffectsCore& Effects)
{
	for (const auto& Column : Columns) { Pending.Add(Column.Key); }
	for (const FIntPoint& Column : Pending) { Effects.SetColumn(Column, {}); }
	Columns.Empty();
	Pending.Empty();
}

void FVoxelLiquidSources::Invalidate(const FIntRect& Changed, FVoxelEffectsCore& Effects)
{
	if (Changed.IsEmpty()) { Clear(Effects); return; }
	for (int32 Z = Changed.Min.Y - 1; Z <= Changed.Max.Y; ++Z)
	{
		for (int32 X = Changed.Min.X - 1; X <= Changed.Max.X; ++X)
		{
			const FIntPoint Column(X, Z);
			if (Columns.Contains(Column)) { Pending.Add(Column); }
		}
	}
}

FIntPoint FVoxelLiquidSources::PopClosest(const FIntPoint& Camera)
{
	FIntPoint Closest;
	double Best = TNumericLimits<double>::Max();
	for (const FIntPoint& Column : Pending)
	{
		const double Distance = FMath::Square(double(Column.X) - Camera.X) + FMath::Square(double(Column.Y) - Camera.Y);
		if (Distance < Best) { Best = Distance; Closest = Column; }
	}
	Pending.Remove(Closest);
	return Closest;
}

void FVoxelLiquidSources::Apply(const FIntPoint& Column, const UVoxelTerrainSubsystem& Terrain, FVoxelEffectsCore& Effects) const
{
	const TArray<FVoxelEffectSpot>* Stored = Columns.Find(Column);
	if (!Stored) { Effects.SetColumn(Column, {}); return; }
	TArray<FVoxelEffectSpot> Resolved = *Stored;
	for (FVoxelEffectSpot& Spot : Resolved)
	{
		Spot.Influence = FVoxelLiquidInfluence::Sample(Terrain, Spot.Block, Spot.bWaterfall);
	}
	Effects.SetColumn(Column, Resolved);
}

void FVoxelLiquidSources::Update(const UVoxelTerrainSubsystem& Terrain, FVoxelEffectsCore& Effects, const FVector& Camera)
{
	constexpr double Side = FVoxelTerrainCore::SectionBlocks;
	const FIntPoint At(FMath::FloorToInt(Camera.X / Side), FMath::FloorToInt(Camera.Z / Side));
	for (int32 Count = 0; Count < 2; ++Count)
	{
		if (Pending.IsEmpty()) { return; }
		Apply(PopClosest(At), Terrain, Effects);
	}
}
