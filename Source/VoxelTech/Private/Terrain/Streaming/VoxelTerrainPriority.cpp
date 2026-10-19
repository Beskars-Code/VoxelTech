#include "Terrain/VoxelTerrainSubsystem.h"

#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "SceneView.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	TAutoConsoleVariable<int32> ViewPriority(TEXT("voxel.Terrain.ViewPriority"), 1,
		TEXT("Prioritize required ground and visible near-terrain columns before background work. Zero restores distance ordering."));

	bool ReadProjection(const APlayerController* Player, FSceneViewProjectionData& Data)
	{
		if (!Player) { return false; }
		const ULocalPlayer* Local = Player->GetLocalPlayer();
		if (!Local || !Local->ViewportClient) { return false; }
		FViewport* Viewport = Local->ViewportClient->Viewport;
		return Viewport && Local->GetProjectionData(Viewport, Data);
	}

	bool ReadView(const APlayerController* Player, bool bEnabled, FSceneViewProjectionData& Data)
	{
		return bEnabled && ReadProjection(Player, Data);
	}

	int64 DistanceSquared(const FIntPoint& Column, const FIntPoint& Origin)
	{
		const int64 X = static_cast<int64>(Column.X) - Origin.X;
		const int64 Y = static_cast<int64>(Column.Y) - Origin.Y;
		return X * X + Y * Y;
	}
}

bool UVoxelTerrainSubsystem::RefreshMeshView()
{
	const bool bEnabled = ViewPriority.GetValueOnGameThread() != 0;
	const auto* Player = GetWorld()->GetFirstPlayerController();
	FSceneViewProjectionData Data;
	const bool bValid = ReadView(Player, bEnabled, Data);
	FVector Position = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	if (Player) { Player->GetPlayerViewPoint(Position, Rotation); }
	if (!MeshViewNeedsRefresh(bEnabled, bValid, Position, Rotation, Data.ProjectionMatrix)) { return false; }
	bViewPriority = bEnabled;
	bMeshViewValid = bValid;
	MeshViewPosition = Position;
	MeshViewRotation = Rotation;
	MeshViewHeight = HighestLevel;
	if (bValid)
	{
		MeshProjection = Data.ProjectionMatrix;
		GetViewFrustumBounds(MeshView, Data.ComputeViewProjectionMatrix(), true, false);
	}
	UE_LOG(LogVoxelTerrain, Verbose, TEXT("Near mesh view: yaw=%.1f pitch=%.1f priority=%d projected=%d queued=%d"),
		Rotation.Yaw, Rotation.Pitch, bViewPriority, bMeshViewValid, MeshQueue.Num());
	return true;
}

bool UVoxelTerrainSubsystem::MeshViewUnchanged(const FVector& Position, const FRotator& Rotation, const FMatrix& Projection) const
{
	return Position.Equals(MeshViewPosition, 300.0) && Rotation.Equals(MeshViewRotation, 5.0)
		&& Projection.Equals(MeshProjection, 0.001);
}

bool UVoxelTerrainSubsystem::MeshViewNeedsRefresh(bool bEnabled, bool bValid, const FVector& Position, const FRotator& Rotation, const FMatrix& Projection) const
{
	if (bEnabled != bViewPriority || bValid != bMeshViewValid) { return true; }
	if (MeshViewHeight != HighestLevel) { return true; }
	return bValid && !MeshViewUnchanged(Position, Rotation, Projection);
}

void UVoxelTerrainSubsystem::RefreshMeshPriorities()
{
	if (RefreshMeshView() || MeshQueueOrigin != WorkOrigin()) { ReprioritizeMeshes(); }
}

bool UVoxelTerrainSubsystem::CacheColumnPriorities()
{
	const TMap<FIntPoint, int32> Previous = MoveTemp(MeshColumnPriorities);
	bool bChanged = Previous.Num() != StoredLevelsByColumn.Num();
	MeshColumnPriorities.Reserve(StoredLevelsByColumn.Num());
	for (const auto& Pair : StoredLevelsByColumn)
	{
		const int32 Priority = ClassifyColumn(Pair.Key);
		bChanged |= Previous.FindRef(Pair.Key) != Priority;
		MeshColumnPriorities.Add(Pair.Key, Priority);
	}
	return bChanged;
}

bool UVoxelTerrainSubsystem::IsRequiredColumn(const FIntPoint& Column) const
{
	return (!bFirstLoadDone && FirstLoadColumns.Contains(Column)) || CollisionColumns.Contains(Column);
}

int32 UVoxelTerrainSubsystem::ClassifyColumn(const FIntPoint& Column) const
{
	if (!bViewPriority) { return 0; }
	if (IsRequiredColumn(Column)) { return 0; }
	if (DetailHeldColumns.Contains(Column) || IsPredictedGroundColumn(Column)) { return 1; }
	return ViewColumnPriority(Column);
}

int32 UVoxelTerrainSubsystem::ViewColumnPriority(const FIntPoint& Column) const
{
	if (!bMeshViewValid) { return 2; }
	const double Span = FVoxelTerrainCore::SectionBlocks * FVoxelTerrainCore::BlockSize;
	const double Height = (MeshViewHeight + 1) * Span;
	const FVector Center((Column.X + 0.5) * Span, (Column.Y + 0.5) * Span, Height * 0.5);
	const FVector Extent(Span * 1.5, Span * 1.5, Height * 0.5 + Span);
	return MeshView.IntersectBox(Center, Extent) ? 2 : 3;
}

bool UVoxelTerrainSubsystem::IsPredictedGroundColumn(const FIntPoint& Column) const
{
	if (!IsTravellingFast()) { return false; }
	const double Span = FVoxelTerrainCore::SectionBlocks * FVoxelTerrainCore::BlockSize;
	const FVector2D Offset((Column.X + 0.5) * Span - GenerationPosition.X, (Column.Y + 0.5) * Span - GenerationPosition.Y);
	const FVector2D Ahead = GenerationVelocity * 0.75;
	const double Along = FMath::Clamp(FVector2D::DotProduct(Offset, Ahead) / Ahead.SizeSquared(), 0.0, 1.0);
	return (Offset - Ahead * Along).SizeSquared() <= FMath::Square(Span * 2.0);
}

int32 UVoxelTerrainSubsystem::ColumnPriority(const FIntPoint& Column) const
{
	return MeshColumnPriorities.FindRef(Column);
}

bool UVoxelTerrainSubsystem::ColumnBefore(const FIntPoint& A, const FIntPoint& B) const
{
	const int32 APriority = ColumnPriority(A);
	const int32 BPriority = ColumnPriority(B);
	if (APriority != BPriority) { return APriority < BPriority; }
	const int64 ADistance = DistanceSquared(A, MeshQueueOrigin);
	const int64 BDistance = DistanceSquared(B, MeshQueueOrigin);
	if (ADistance != BDistance) { return ADistance < BDistance; }
	if (A.X != B.X) { return A.X < B.X; }
	return A.Y < B.Y;
}
