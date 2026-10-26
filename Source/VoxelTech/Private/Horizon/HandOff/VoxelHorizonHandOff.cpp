#include "Horizon/HandOff/VoxelHorizonHandOff.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Horizon/Tiles/VoxelHorizonTiles.h"
#include "Horizon/VoxelHorizonCore.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Terrain/VoxelTerrainSubsystem.h"

namespace
{
	constexpr int32 MaskSide = FVoxelHorizonHandOff::MaskSide;
	constexpr int32 SectionSide = 15;
	/** Far terrain fades in over near chunks across the last SeamShare of the detail radius, and covers them out to
	 *  SeamOverhang centimeters past it (a drawn column reaches at most its diagonal, 21 m, farther). */
	constexpr float SeamShare = 0.125f;
	constexpr float SeamOverhang = 3000.f;
	constexpr double FadeFollowSeconds = 0.05;
	constexpr float WeightSpeed = 4.f;
	constexpr float MaxFadeStep = 0.1f;
	constexpr double ChunkSpan = SectionSide * 100.0;

	double ColumnDistance(const FIntPoint& Column, const FVector& Camera)
	{
		return FVector2D::Distance(FVector2D((Column.X + 0.5) * ChunkSpan, (Column.Y + 0.5) * ChunkSpan), FVector2D(Camera.X, Camera.Y));
	}

	/** Whether near terrain draws every chunk column the tile spans. */
	bool AllColumnsDrawn(const TSet<FIntPoint>& Columns, const FVoxelHorizonTileKey& Key)
	{
		const int32 Span = 2 << Key.Level;
		for (int32 Z = Key.Z * Span; Z < (Key.Z + 1) * Span; ++Z)
		{
			for (int32 X = Key.X * Span; X < (Key.X + 1) * Span; ++X)
			{
				if (!Columns.Contains(FIntPoint(X, Z))) { return false; }
			}
		}
		return true;
	}

	/** The chunk column at the coverage mask's corner: centered on the camera's, moved to keep every covered column when they fit. */
	FIntPoint FindMaskOrigin(const FIntPoint& CameraChunk, const TSet<FIntPoint>& Columns)
	{
		FIntPoint Origin(CameraChunk.X - MaskSide / 2, CameraChunk.Y - MaskSide / 2);
		if (Columns.IsEmpty()) { return Origin; }
		FIntPoint First(MAX_int32, MAX_int32), Last(MIN_int32, MIN_int32);
		for (const FIntPoint& Column : Columns)
		{
			First = FIntPoint(FMath::Min(First.X, Column.X), FMath::Min(First.Y, Column.Y));
			Last = FIntPoint(FMath::Max(Last.X, Column.X), FMath::Max(Last.Y, Column.Y));
		}
		if (Last.X - First.X < MaskSide && Last.Y - First.Y < MaskSide)
		{
			Origin.X = FMath::Clamp(Origin.X, Last.X - MaskSide + 1, First.X);
			Origin.Y = FMath::Clamp(Origin.Y, Last.Y - MaskSide + 1, First.Y);
		}
		return Origin;
	}

	bool InsideMask(const FIntPoint& Pixel)
	{
		return Pixel.X >= 0 && Pixel.Y >= 0 && Pixel.X < MaskSide && Pixel.Y < MaskSide;
	}

	/** The near contribution over the square at Origin: zero where no near column draws. */
	TArray<uint8> CoverageMaskOf(const TMap<FIntPoint, float>& Weights, const FIntPoint& Origin)
	{
		TArray<uint8> Mask;
		Mask.SetNumZeroed(MaskSide * MaskSide);
		for (const auto& Pair : Weights)
		{
			const FIntPoint Pixel = Pair.Key - Origin;
			if (InsideMask(Pixel)) { Mask[Pixel.X + Pixel.Y * MaskSide] = static_cast<uint8>(FMath::RoundToInt(Pair.Value * 255.f)); }
		}
		return Mask;
	}
}

FVoxelHorizonHandOff::FVoxelHorizonHandOff(UWorld& InWorld, UMaterialParameterCollection& InParameters, UTexture2D& InCoverage, double InFollowSeconds)
	: World(InWorld)
	, Parameters(InParameters)
	, Coverage(InCoverage)
	, FollowSeconds(FMath::Min(InFollowSeconds, FadeFollowSeconds))
{
}

TSet<FIntPoint> FVoxelHorizonHandOff::CoveredColumns(const FVector& Camera, double Radius) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_CoveredColumns);
	TSet<FIntPoint> Columns;
	World.GetSubsystem<UVoxelTerrainSubsystem>()->GetRenderedChunks(Columns);
	// Columns reaching the seam keep their far tiles, which fade in over them there (UpdateSeam).
	const double SeamStart = Radius * (1.0 - SeamShare);
	const double Chunk = SectionSide * 100.0;
	for (auto It = Columns.CreateIterator(); It; ++It)
	{
		const double FarX = FMath::Max(FMath::Abs(Camera.X - It->X * Chunk), FMath::Abs(Camera.X - (It->X + 1) * Chunk));
		const double FarY = FMath::Max(FMath::Abs(Camera.Y - It->Y * Chunk), FMath::Abs(Camera.Y - (It->Y + 1) * Chunk));
		if (FarX * FarX + FarY * FarY >= SeamStart * SeamStart) { It.RemoveCurrent(); }
	}
	return Columns;
}

bool FVoxelHorizonHandOff::Covers(const TSet<FIntPoint>& Columns, const FVoxelHorizonTileKey& Key, const FVector& Camera, double Radius)
{
	// A tile spans 2 << Level chunk columns a side; past level 3 (256 columns) near terrain never covers one whole.
	if (Key.Level > 3 || Columns.IsEmpty()) { return false; }
	// Covered columns all lie inside the seam, so a tile reaching past it is not covered.
	const double Side = Key.Side() * 100.0;
	const double FarX = FMath::Max(FMath::Abs(Camera.X - Key.X * Side), FMath::Abs(Camera.X - (Key.X + 1) * Side));
	const double FarY = FMath::Max(FMath::Abs(Camera.Y - Key.Z * Side), FMath::Abs(Camera.Y - (Key.Z + 1) * Side));
	const double SeamStart = Radius * (1.0 - SeamShare);
	if (FarX * FarX + FarY * FarY >= SeamStart * SeamStart) { return false; }
	return AllColumnsDrawn(Columns, Key);
}

void FVoxelHorizonHandOff::FollowDrawn(const FVoxelHorizonTiles& Tiles, const FVector& Camera, double Now, TFunctionRef<double()> RadiusNow)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_FollowDrawn);
	if (Now < NextHandOff || Camera.X == MAX_dbl) { return; }
	NextHandOff = Now + FollowSeconds;
	const double Radius = RadiusNow();
	RefreshCoverageMask(Camera, Radius, Tiles);
	HandOff(Tiles, Camera, Radius);
}

void FVoxelHorizonHandOff::HandOff(const FVoxelHorizonTiles& Tiles, const FVector& Camera, double Radius)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_HandOff);
	UVoxelTerrainSubsystem* Terrain = World.GetSubsystem<UVoxelTerrainSubsystem>();
	TSet<FIntPoint> Shown, Held;
	Terrain->GetRenderedChunks(Shown);
	for (const FIntPoint& Column : Shown)
	{
		if (Terrain->IsInsideDetailRange(Column, Camera, Radius)) { continue; }
		if (!FarReady(Column, Camera, Radius, Tiles) || NearWeight(Column) > 0.f) { Held.Add(Column); }
	}
	Terrain->SetDetailView(Camera, Radius, Held);
}

void FVoxelHorizonHandOff::UpdateSeam(double Radius, double Reach, float Pull)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_UpdateSeam);
	const float Detail = static_cast<float>(Radius);
	const FLinearColor Seam(Detail * (1.f - SeamShare), Detail, Detail + SeamOverhang, Pull);
	auto* Values = World.GetParameterCollectionInstance(&Parameters);
	Values->SetVectorParameterValue(TEXT("DetailSeam"), Seam);
	Values->SetScalarParameterValue(TEXT("HorizonDistance"), Reach > 0 ? Reach * 100.0 : 1.0e9);
}

bool FVoxelHorizonHandOff::FarReady(const FIntPoint& Column, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles) const
{
	return ColumnDistance(Column, Camera) <= Radius + SeamOverhang ? Tiles.IsBoundaryReady(Column) : Tiles.IsSettled(Column);
}

float FVoxelHorizonHandOff::TargetWeight(const FIntPoint& Column, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles) const
{
	if (!FarReady(Column, Camera, Radius, Tiles)) { return 1.f; }
	return static_cast<float>(FMath::Clamp((Radius - ColumnDistance(Column, Camera)) / FMath::Max(Radius * SeamShare, 1.0), 0.0, 1.0));
}

float FVoxelHorizonHandOff::NearWeight(const FIntPoint& Column) const
{
	const float* Weight = NearWeights.Find(Column);
	return Weight ? *Weight : 1.f;
}

void FVoxelHorizonHandOff::FadeColumn(const FIntPoint& Column, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles, float DeltaSeconds)
{
	float* Weight = NearWeights.Find(Column);
	if (!Weight) { NearWeights.Add(Column, 1.f); return; }
	*Weight = FMath::FInterpConstantTo(*Weight, TargetWeight(Column, Camera, Radius, Tiles), DeltaSeconds, WeightSpeed);
}

void FVoxelHorizonHandOff::UpdateWeights(const TSet<FIntPoint>& Shown, const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_UpdateWeights);
	const double Now = FPlatformTime::Seconds();
	const float Delta = LastWeightUpdate < 0 ? 0.f : static_cast<float>(FMath::Clamp(Now - LastWeightUpdate, 0.0, double(MaxFadeStep)));
	LastWeightUpdate = Now;
	for (auto It = NearWeights.CreateIterator(); It; ++It) { if (!Shown.Contains(It.Key())) { It.RemoveCurrent(); } }
	for (const FIntPoint& Column : Shown) { FadeColumn(Column, Camera, Radius, Tiles, Delta); }
}

bool FVoxelHorizonHandOff::RefreshCoverageMask(const FVector& Camera, double Radius, const FVoxelHorizonTiles& Tiles)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_RefreshCoverageMask);
	TSet<FIntPoint> Shown;
	World.GetSubsystem<UVoxelTerrainSubsystem>()->GetRenderedChunks(Shown);
	UpdateWeights(Shown, Camera, Radius, Tiles);
	const FIntPoint CameraChunk(FMath::FloorToInt32(Camera.X / ChunkSpan), FMath::FloorToInt32(Camera.Y / ChunkSpan));
	const FIntPoint Origin = FindMaskOrigin(CameraChunk, Shown);
	return UploadMask(Origin, CoverageMaskOf(NearWeights, Origin));
}

bool FVoxelHorizonHandOff::UploadMask(const FIntPoint& Origin, TArray<uint8> Mask)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_UploadMask);
	if (Origin == MaskOrigin && Mask == LastMask) { return false; }
	MaskOrigin = Origin;
	LastMask = MoveTemp(Mask);
	uint8* Pixels = new uint8[LastMask.Num()];
	FMemory::Memcpy(Pixels, LastMask.GetData(), LastMask.Num());
	Coverage.UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, MaskSide, MaskSide), MaskSide, 1, Pixels,
		[](uint8* Data, const FUpdateTextureRegion2D* Regions) { delete[] Data; delete Regions; });
	World.GetParameterCollectionInstance(&Parameters)->SetVectorParameterValue(TEXT("CoverageBounds"),
		FLinearColor(Origin.X * ChunkSpan, Origin.Y * ChunkSpan, MaskSide * ChunkSpan, 0.f));
	return true;
}

void FVoxelHorizonHandOff::ReleaseDetailView()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonHandOff_ReleaseDetailView);
	World.GetParameterCollectionInstance(&Parameters)->SetScalarParameterValue(TEXT("HorizonEnabled"), 0.f);
	NearWeights.Reset();
	TArray<uint8> EmptyMask;
	EmptyMask.SetNumZeroed(MaskSide * MaskSide);
	UploadMask(FIntPoint::ZeroValue, MoveTemp(EmptyMask));
	LastMask.Reset();
	MaskOrigin = FIntPoint(MAX_int32, MAX_int32);
	LastWeightUpdate = -1;
	NextHandOff = 0;
	const APlayerController* Player = World.GetFirstPlayerController();
	FVector View = FVector::ZeroVector;
	FRotator Rotation;
	if (Player) { Player->GetPlayerViewPoint(View, Rotation); }
	World.GetSubsystem<UVoxelTerrainSubsystem>()->SetDetailView(View, 1.0e20);
}
