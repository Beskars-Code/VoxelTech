#include "VoxelLightningShape.h"

namespace
{
	/** How high the channel starts above the strike, and how far to the side, in centimeters. */
	constexpr float CloudBase = 110000.f;
	constexpr float CloudDrift = 20000.f;
	/** Halvings of the main channel (2^9 segments of about 2.5 m), of a fork and of a fork's fork. */
	constexpr int32 MainPasses = 9;
	constexpr int32 ForkPasses = 6;
	constexpr int32 TwigPasses = 5;
	/** How far a segment's middle moves sideways when halved, at most, as a share of its length; the first
	 *  passes move less, so the channel bends gently overall and kinks sharply up close. */
	constexpr float Roughness = 0.26f;
	constexpr float FirstPassRoughness = 0.1f;
	constexpr int32 PassesToFullRoughness = 3;
	/** Forks of forks, and no deeper; how many fork off the main channel and off each fork, fewest and most. */
	constexpr int32 DeepestFork = 2;
	constexpr int32 MainForks[2] = {6, 12};
	constexpr int32 ForkForks[2] = {0, 3};
	/** A fork's length as a share of the main channel's, shortest and longest, before it shortens near the ground. */
	constexpr float ForkLength[2] = {0.1f, 0.3f};
	/** A fork's width and brightness as a share of where it leaves its parent, at its root and at its tip. */
	constexpr float ForkWidth[2] = {0.5f, 0.15f};
	constexpr float ForkBrightness[2] = {0.6f, 0.1f};
	/** The glow where the channel leaves the cloud, as a share of the channel's length, and where it lands, in core widths. */
	constexpr float CloudGlowSize = 0.3f;
	constexpr float CloudGlowBrightness = 0.06f;
	constexpr float LandingGlowSize = 2.5f;

	FColor LookOf(float Brightness, float Reach, bool bFork, bool bCore)
	{
		const auto Byte = [](float Value) { return static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Value, 0.f, 1.f) * 255.f)); };
		return FColor(Byte(Brightness), Byte(Reach), bFork ? 255 : 0, bCore ? 255 : 0);
	}

	/** A jagged path from Start to End: each pass halves every segment and moves its middle sideways. */
	TArray<FVector> Jagged(FRandomStream& Random, const FVector& Start, const FVector& End, int32 Passes)
	{
		TArray<FVector> Points{Start, End};
		for (int32 Pass = 0; Pass < Passes; ++Pass)
		{
			const float Rough = FMath::Lerp(FirstPassRoughness, Roughness, FMath::Min(1.f, static_cast<float>(Pass) / PassesToFullRoughness));
			TArray<FVector> Finer;
			Finer.Reserve(Points.Num() * 2);
			for (int32 Index = 0; Index + 1 < Points.Num(); ++Index)
			{
				const FVector Along = Points[Index + 1] - Points[Index];
				const FVector Side = FVector::CrossProduct(Along, Random.GetUnitVector()).GetSafeNormal();
				Finer.Add(Points[Index]);
				Finer.Add((Points[Index] + Points[Index + 1]) * 0.5 + Side * Along.Size() * Random.FRandRange(-Rough, Rough));
			}
			Finer.Add(End);
			Points = MoveTemp(Finer);
		}
		return Points;
	}

	/** Each point's distance from the path's start, along the path. */
	TArray<float> Distances(const TArray<FVector>& Path)
	{
		TArray<float> Along{0.f};
		for (int32 Index = 1; Index < Path.Num(); ++Index)
		{
			Along.Add(Along.Last() + static_cast<float>(FVector::Dist(Path[Index - 1], Path[Index])));
		}
		return Along;
	}
}

FVoxelLightningShape::FVoxelLightningShape(FRandomStream& Random, const FVector& InCamera, float Width, float InSpread)
	: Camera(InCamera)
	, Spread(InSpread)
{
	const FVector Top(Random.FRandRange(-CloudDrift, CloudDrift), Random.FRandRange(-CloudDrift, CloudDrift), CloudBase * Random.FRandRange(0.9f, 1.3f));
	const TArray<FVector> Path = Jagged(Random, Top, FVector::ZeroVector, MainPasses);
	const TArray<float> Along = Distances(Path);
	MainLength = Along.Last();
	TArray<FPoint> Main;
	for (int32 Index = 0; Index < Path.Num(); ++Index)
	{
		const float Reach = Along[Index] / MainLength;
		// Brightens below the cloud, so the channel seems to come out of it.
		Main.Add({Path[Index], Width, FMath::Clamp(Reach * 5.f, 0.3f, 1.f), Reach});
	}
	AddLine(Main, false);
	AddForks(Random, Main, 1);
	AddGlow(Top, MainLength * CloudGlowSize, CloudGlowBrightness, 0.f, false);
	// A white-hot point where it lands.
	AddGlow(FVector::ZeroVector, Width * Spread * LandingGlowSize, 1.f, 1.f, true);
}

void FVoxelLightningShape::AddForks(FRandomStream& Random, const TArray<FPoint>& Parent, int32 Depth)
{
	if (Depth > DeepestFork) { return; }
	const int32 (&Range)[2] = Depth == 1 ? MainForks : ForkForks;
	const int32 Count = Random.RandRange(Range[0], Range[1]);
	for (int32 Fork = 0; Fork < Count; ++Fork)
	{
		const TArray<FPoint> Line = ForkOff(Random, Parent, Depth);
		AddLine(Line, true);
		AddForks(Random, Line, Depth + 1);
	}
}

TArray<FVoxelLightningShape::FPoint> FVoxelLightningShape::ForkOff(FRandomStream& Random, const TArray<FPoint>& Parent, int32 Depth) const
{
	const int32 At = Random.RandRange(Parent.Num() / 20, Parent.Num() * 9 / 10);
	const FPoint& Root = Parent[At];
	// Away from the parent and downward, shorter the nearer the ground.
	FVector Direction = (Parent[At + 1].Position - Parent[At - 1].Position).GetSafeNormal() + Random.GetUnitVector() * 0.9;
	Direction.Z = FMath::Min(Direction.Z, -0.25);
	const float Length = MainLength * Random.FRandRange(ForkLength[0], ForkLength[1]) * (1.1f - Root.Reach) / Depth;
	const TArray<FVector> Path = Jagged(Random, Root.Position, Root.Position + Direction.GetSafeNormal() * Length, Depth == 1 ? ForkPasses : TwigPasses);
	const TArray<float> Along = Distances(Path);
	TArray<FPoint> Line;
	for (int32 Index = 0; Index < Path.Num(); ++Index)
	{
		const float Share = Along[Index] / Along.Last();
		Line.Add({Path[Index], Root.Width * FMath::Lerp(ForkWidth[0], ForkWidth[1], Share), Root.Brightness * FMath::Lerp(ForkBrightness[0], ForkBrightness[1], Share),
			Root.Reach + Along[Index] / MainLength});
	}
	return Line;
}

void FVoxelLightningShape::AddLine(const TArray<FPoint>& Line, bool bFork)
{
	const int32 First = Vertices.Num();
	for (int32 Index = 0; Index < Line.Num(); ++Index)
	{
		const FPoint& Point = Line[Index];
		const FVector Along = Line[FMath::Min(Index + 1, Line.Num() - 1)].Position - Line[FMath::Max(Index - 1, 0)].Position;
		const FVector Side = FVector::CrossProduct(Along, Camera - Point.Position).GetSafeNormal() * Point.Width * Spread * 0.5f;
		const FColor Look = LookOf(Point.Brightness, Point.Reach, bFork, true);
		Vertices.Append({Point.Position - Side, Point.Position + Side});
		Offsets.Append({FVector2D(0.0, -1.0), FVector2D(0.0, 1.0)});
		Looks.Append({Look, Look});
		if (Index == 0) { continue; }
		const int32 At = First + Index * 2;
		Triangles.Append({At - 2, At - 1, At + 1, At - 2, At + 1, At});
	}
}

void FVoxelLightningShape::AddGlow(const FVector& Center, float Radius, float Brightness, float Reach, bool bCore)
{
	const FVector View = (Camera - Center).GetSafeNormal();
	const FVector Level = FMath::Abs(View.Z) > 0.99 ? FVector::ForwardVector : FVector::UpVector;
	const FVector Right = FVector::CrossProduct(View, Level).GetSafeNormal();
	const FVector Up = FVector::CrossProduct(Right, View) * Radius;
	const FVector Across = Right * Radius;
	const int32 First = Vertices.Num();
	const FColor Look = LookOf(Brightness, Reach, false, bCore);
	Vertices.Append({Center - Across - Up, Center + Across - Up, Center + Across + Up, Center - Across + Up});
	Offsets.Append({FVector2D(-1.0, -1.0), FVector2D(1.0, -1.0), FVector2D(1.0, 1.0), FVector2D(-1.0, 1.0)});
	Looks.Append({Look, Look, Look, Look});
	Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3});
}
