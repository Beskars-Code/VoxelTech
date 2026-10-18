#include "Terrain/VoxelTerrainSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Player/VoxelCharacter.h"
#include "Player/VoxelLocationSubsystem.h"
#include "Terrain/VoxelChunkActor.h"

namespace
{
	TAutoConsoleVariable<int32> LazyDetail(TEXT("voxel.Terrain.LazyDetail"), 1, TEXT("Build detailed geometry only near the camera, arrival and player collision area."));
	constexpr double ColumnSpan = 1500.0;
	/** The detail range when the horizon sets none (it is off or not started), in Unreal centimeters. */
	constexpr double FallbackDetailRadius = 38400.0;
	/** A detail radius past this asks for every stored column: the horizon is off. */
	constexpr double UnlimitedDetailRadius = 1.0e10;
	/** Chunk columns received past the detail range, so the columns its meshes read beside them are there too. */
	constexpr int32 ReceiveMarginChunks = 2;

	FIntPoint GroundColumn(const FVector& Position)
	{
		return FIntPoint(FMath::FloorToInt(Position.X / ColumnSpan), FMath::FloorToInt(Position.Y / ColumnSpan));
	}

	/** The chunk column holding a world block position (x east, z south). */
	FIntPoint BlockColumn(double X, double Z)
	{
		return GroundColumn(FVector(X * 100.0, Z * 100.0, 0.0));
	}
}

bool UVoxelTerrainSubsystem::WantsColumn(const FIntPoint& Column) const
{
	return !LazyDetail.GetValueOnGameThread() || WantedMeshColumns.Contains(Column);
}

bool UVoxelTerrainSubsystem::IsColumnLoaded(const FIntPoint& Column) const
{
	return SectionCells && StoredLevelsByColumn.Contains(Column) && SectionCells->IsReceived({Column, 0});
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
			if (IsColumnLoaded(Column) && IsInsideDetailRange(Column, Center, Radius)) { Out.Add(Column); }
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
			if (IsColumnLoaded(Column)) { Out.Add(Column); }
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
		AddGroundColumns(Out, BlockColumn(Saved->X, Saved->Z));
	}
	if (!SpawnLocation && SpawnColumn)
	{
		AddGroundColumns(Out, SpawnChunk());
	}
}

void UVoxelTerrainSubsystem::RefreshCollision()
{
	TSet<FIntPoint> Next;
	AddCollisionColumns(Next);
	const TSet<FIntPoint> Previous = MoveTemp(CollisionColumns);
	CollisionColumns = MoveTemp(Next);
	// A column with no actor yet gets its collision when it is first drawn (RebuildChunk).
	const auto SetCollision = [this](const FIntPoint& Column, bool bCollision)
	{
		const TObjectPtr<AVoxelChunkActor>* Actor = ChunkActors.Find(Column);
		if (Actor && *Actor) { (*Actor)->SetCollision(bCollision); }
	};
	for (const auto& Column : Previous.Difference(CollisionColumns)) { SetCollision(Column, false); }
	for (const auto& Column : CollisionColumns.Difference(Previous)) { SetCollision(Column, true); }
}

void UVoxelTerrainSubsystem::RefreshDetailWork()
{
	if (!Core || !SectionCells) { return; }
	SectionCells->Follow(SquaresToReceive());
	RefreshCollision();
	const TSet<FIntPoint> Previous = MoveTemp(WantedMeshColumns);
	WantedMeshColumns = BuildWantedColumns();
	ReprioritizeMeshes();
	for (const auto& Column : Previous.Difference(WantedMeshColumns)) { RetireDetailColumn(Column); }
	for (const auto& Column : WantedMeshColumns.Difference(Previous)) { ResumeColumn(Column); }
	ScheduleRebuild();
	for (const auto& Pair : ChunkActors) { UpdateRayTracing(*Pair.Value); }
}

TArray<FVoxelChunkSquare> UVoxelTerrainSubsystem::SquaresToReceive() const
{
	TArray<FVoxelChunkSquare> Squares;
	if (const TOptional<FIntPoint> Player = PlayerChunk()) { Squares.Add({*Player, ReceiveRadius()}); }
	// Placing spawn needs its ground, even for a player who arrives elsewhere.
	if (SpawnColumn && !SpawnLocation) { Squares.Add({SpawnChunk(), 1}); }
	return Squares;
}

TOptional<FIntPoint> UVoxelTerrainSubsystem::PlayerChunk() const
{
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const AVoxelCharacter* Character = Controller ? Cast<AVoxelCharacter>(Controller->GetPawn()) : nullptr;
	if (Character && Character->HasArrived()) { return GroundColumn(Character->GetActorLocation()); }
	return ArrivalChunk();
}

TOptional<FIntPoint> UVoxelTerrainSubsystem::ArrivalChunk() const
{
	const UVoxelLocationSubsystem* Locations = GetWorld()->GetSubsystem<UVoxelLocationSubsystem>();
	if (!Locations->IsReady()) { return {}; }
	if (const TOptional<FVector> Saved = Locations->GetLocation(WorldId)) { return BlockColumn(Saved->X, Saved->Z); }
	if (!SpawnColumn) { return {}; }
	return SpawnChunk();
}

int32 UVoxelTerrainSubsystem::ReceiveRadius() const
{
	const double Radius = DetailCenter && DetailRadius <= UnlimitedDetailRadius ? DetailRadius : FallbackDetailRadius;
	return FMath::CeilToInt32(Radius / ColumnSpan) + ReceiveMarginChunks;
}

TSet<FIntPoint> UVoxelTerrainSubsystem::BuildWantedColumns() const
{
	TSet<FIntPoint> Next = DetailHeldColumns;
	AddCollisionColumns(Next);
	if (!bFirstLoadDone) { Next.Append(FirstLoadColumns); }
	if (!LazyDetail.GetValueOnGameThread() || DetailRadius > UnlimitedDetailRadius)
	{
		for (const auto& Pair : StoredLevelsByColumn)
		{
			if (IsColumnLoaded(Pair.Key)) { Next.Add(Pair.Key); }
		}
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
	AddViewColumns(Out, DetailCenter.Get(Center), DetailCenter.IsSet() ? DetailRadius : FallbackDetailRadius);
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
