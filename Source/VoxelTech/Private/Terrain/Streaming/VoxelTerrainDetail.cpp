#include "Terrain/VoxelTerrainSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Player/VoxelLocationSubsystem.h"
#include "Terrain/VoxelChunkActor.h"

namespace
{
	TAutoConsoleVariable<int32> LazyDetail(TEXT("voxel.Terrain.LazyDetail"), 1, TEXT("Build detailed geometry only near the camera, arrival and player collision area."));
	constexpr double ColumnSpan = 1500.0;
	FIntPoint GroundColumn(const FVector& Position)
	{
		return FIntPoint(FMath::FloorToInt(Position.X / ColumnSpan), FMath::FloorToInt(Position.Y / ColumnSpan));
	}
}

bool UVoxelTerrainSubsystem::WantsColumn(const FIntPoint& Column) const
{
	return !LazyDetail.GetValueOnGameThread() || WantedMeshColumns.Contains(Column);
}

void UVoxelTerrainSubsystem::AddViewColumns(TSet<FIntPoint>& Out, const FVector& Center, double Radius) const
{
	const FIntPoint First = GroundColumn(Center - FVector(Radius, Radius, 0));
	const FIntPoint Last = GroundColumn(Center + FVector(Radius, Radius, 0));
	for (int32 Y = First.Y; Y <= Last.Y; ++Y)
	{
		for (int32 X = First.X; X <= Last.X; ++X)
		{
			const FIntPoint Column(X, Y);
			if (!StoredLevelsByColumn.Contains(Column)) { continue; }
			if (IsInsideDetailRange(Column, Center, Radius)) { Out.Add(Column); }
		}
	}
}

void UVoxelTerrainSubsystem::AddGroundColumns(TSet<FIntPoint>& Out, const FIntPoint& Center) const
{
	for (int32 Y = -1; Y <= 1; ++Y)
	{
		for (int32 X = -1; X <= 1; ++X)
		{
			const FIntPoint Column = Center + FIntPoint(X, Y);
			if (StoredLevelsByColumn.Contains(Column)) { Out.Add(Column); }
		}
	}
}

void UVoxelTerrainSubsystem::AddCollisionColumns(TSet<FIntPoint>& Out) const
{
	const auto* Controller = GetWorld()->GetFirstPlayerController();
	if (Controller)
	{
		if (const APawn* Pawn = Controller->GetPawn()) { AddGroundColumns(Out, GroundColumn(Pawn->GetActorLocation())); }
	}
	if (const auto Saved = GetWorld()->GetSubsystem<UVoxelLocationSubsystem>()->GetLocation(WorldId))
	{
		AddGroundColumns(Out, GroundColumn(FVector(Saved->X * 100.0, Saved->Z * 100.0, 0)));
	}
	if (!SpawnLocation && SpawnColumn)
	{
		AddGroundColumns(Out, GroundColumn(FVector(SpawnColumn->X * 100.0, SpawnColumn->Y * 100.0, 0)));
	}
}

void UVoxelTerrainSubsystem::RefreshDetailWork()
{
	if (!Core) { return; }
	const TSet<FIntPoint> Previous = MoveTemp(WantedMeshColumns);
	WantedMeshColumns = BuildWantedColumns();
	for (const auto& Column : Previous.Difference(WantedMeshColumns)) { RetireDetailColumn(Column); }
	for (const auto& Column : WantedMeshColumns.Difference(Previous)) { ResumeColumn(Column); }
	ScheduleRebuild();
	for (const auto& Pair : ChunkActors) { UpdateRayTracing(*Pair.Value); }
}

TSet<FIntPoint> UVoxelTerrainSubsystem::BuildWantedColumns() const
{
	TSet<FIntPoint> Next = DetailHeldColumns;
	AddCollisionColumns(Next);
	if (!bFirstLoadDone) { Next.Append(FirstLoadColumns); }
	if (!LazyDetail.GetValueOnGameThread() || DetailRadius > 1.0e10)
	{
		for (const auto& Pair : StoredLevelsByColumn) { Next.Add(Pair.Key); }
	}
	else
	{
		AddCameraColumns(Next);
	}
	return Next;
}

void UVoxelTerrainSubsystem::AddCameraColumns(TSet<FIntPoint>& Out) const
{
	FVector Center = FVector::ZeroVector;
	FRotator Rotation;
	if (const auto* Controller = GetWorld()->GetFirstPlayerController()) { Controller->GetPlayerViewPoint(Center, Rotation); }
	AddViewColumns(Out, DetailCenter.Get(Center), DetailCenter.IsSet() ? DetailRadius : 38400.0);
}

void UVoxelTerrainSubsystem::ResumeColumn(const FIntPoint& Column)
{
	const auto* Levels = StoredLevelsByColumn.Find(Column);
	if (!Levels) { return; }
	for (int32 Level : *Levels) { EnqueueMesh(FSectionKey(Column.X, Level, Column.Y)); }
}

void UVoxelTerrainSubsystem::RetireDetailColumn(const FIntPoint& Column)
{
	TObjectPtr<AVoxelChunkActor> Actor;
	if (ChunkActors.RemoveAndCopyValue(Column, Actor)) { Actor->Destroy(); }
	TellEffectSpots(Column, {});
	DirtyChunks.Remove(Column);
	const auto* Levels = StoredLevelsByColumn.Find(Column);
	if (!Levels) { return; }
	for (int32 Level : *Levels)
	{
		const FSectionKey Key(Column.X, Level, Column.Y);
		SectionMeshes.Remove(Key);
		PendingMeshes.Add(Key);
	}
}

bool UVoxelTerrainSubsystem::HasReadyDirtyColumn() const
{
	for (const auto& Column : DirtyChunks)
	{
		if (WantsColumn(Column) && IsColumnReady(Column)) { return true; }
	}
	return false;
}
