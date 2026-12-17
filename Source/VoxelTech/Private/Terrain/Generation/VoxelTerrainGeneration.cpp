#include "Terrain/VoxelTerrainSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "Player/VoxelCharacter.h"
#include "Player/VoxelLocationSubsystem.h"
#include "ModuleBindings/Tables/WorldTable.g.h"
#include "ModuleBindings/Tables/NewMapTable.g.h"
#include "ModuleBindings/Tables/SectionTable.g.h"
#include "ModuleBindings/Tables/WorldSpawnTable.g.h"
#include "Terrain/Generation/VoxelColumnGeneration.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 Side = FVoxelTerrainCore::SectionBlocks;
	constexpr double Span = Side * FVoxelTerrainCore::BlockSize;
	constexpr int32 MapRadius = 11;

	void AddSquare(TMap<FIntPoint, int64>& Priorities, FIntPoint Center, int32 Radius, int32 Half, int32 Class, int32 Step = 0)
	{
		for (int32 Z = FMath::Max(-Half, Center.Y - Radius); Z <= FMath::Min(Half - 1, Center.Y + Radius); ++Z)
		{
			for (int32 X = FMath::Max(-Half, Center.X - Radius); X <= FMath::Min(Half - 1, Center.X + Radius); ++X)
			{
				const int64 DX = int64(X) - Center.X, DZ = int64(Z) - Center.Y;
				const int64 Rank = (int64(Class) << 56) + (int64(Step) << 48) + DX * DX + DZ * DZ;
				int64& Existing = Priorities.FindOrAdd(FIntPoint(X, Z), MAX_int64);
				Existing = FMath::Min(Existing, Rank);
			}
		}
	}
}

void UVoxelTerrainSubsystem::StartGeneration()
{
	GetWorld()->GetTimerManager().SetTimer(GenerationTimer, this, &UVoxelTerrainSubsystem::PumpGeneration, 0.02f, true);
	PumpGeneration();
}

bool UVoxelTerrainSubsystem::RefreshGenerationIdentity()
{
	auto* Link = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (!Link->AreTablesReady()) { return false; }
	UDbConnection* Connection = Link->GetConnection();
	const FWorldType World = Connection->Db->World->Id->Find(WorldId);
	if (World.Id != WorldId) { return false; }
	UseGenerationMap(World.Seed, Connection->Db->NewMap->WorldId->Find(WorldId).Clearing);
	if (bGenerationClearing) { return false; }
	if (!Generation) { CreateGenerationSource(*Connection); }
	return true;
}

void UVoxelTerrainSubsystem::UseGenerationMap(uint64 Seed, bool Clearing)
{
	if (Seed == GenerationSeed && Clearing == bGenerationClearing) { return; }
	ResetGeneratedTerrain();
	GenerationSeed = Seed;
	bGenerationClearing = Clearing;
}

void UVoxelTerrainSubsystem::CreateGenerationSource(UDbConnection& Connection)
{
	Generation = FVoxelColumnGeneration::Create(Core, GenerationSeed);
	for (const auto& Row : Connection.Db->Section->Iter()) { StoreSection(Row); }
	for (const auto& Row : Connection.Db->WorldSpawn->Iter()) { if (Row.WorldId == WorldId) { UseSpawn(Row); } }
}

bool UVoxelTerrainSubsystem::IsGenerationReady()
{
	if (Generation->Problem().IsEmpty()) { return Generation->GetGenerator().IsValid(); }
	StartProblem = FText::FromString(Generation->Problem());
	return false;
}

void UVoxelTerrainSubsystem::PumpGeneration()
{
	if (!Core || !RefreshGenerationIdentity()) { return; }
	const int32 Workers = FMath::Clamp(FPlatformMisc::NumberOfCoresIncludingHyperthreads() / 2, 4, 16);
	Generation->Pump(Workers);
	if (!IsGenerationReady()) { return; }
	SampleTravel();
	const double Now = GetWorld()->GetTimeSeconds();
	if (GenerationRequestTime < 0 || Now - GenerationRequestTime >= 0.1)
	{
		GenerationRequestTime = Now;
		RefreshGenerationRequests();
	}
	ApplyGeneratedColumns();
	Generation->Pump(Workers);
}

void UVoxelTerrainSubsystem::ApplyGeneratedColumns()
{
	FVoxelGeneratedColumn Column;
	const double Began = FPlatformTime::Seconds();
	int32 Taken = 0;
	while (Taken < 12 && Generation->TakeCompleted(Column))
	{
		CommitGeneratedColumn(MoveTemp(Column));
		++Taken;
		if (FPlatformTime::Seconds() - Began >= 0.0015) { break; }
	}
	if (Taken > 0) { RefreshDetailWork(); TryCompleteFirstLoad(); TryPlacePlayer(); }
}

void UVoxelTerrainSubsystem::SampleTravel()
{
	const auto* Controller = GetWorld()->GetFirstPlayerController();
	const auto* Character = Controller ? Cast<AVoxelCharacter>(Controller->GetPawn()) : nullptr;
	const auto Center = PlayerChunk();
	if (!Center) { return; }
	const FVector Position = Character && Character->HasArrived() ? Character->GetActorLocation() : FVector(Center->X * Span, Center->Y * Span, 0);
	const FVector2D Next(Position.X, Position.Y);
	const double Now = GetWorld()->GetTimeSeconds();
	RecordTravel(Next, Now, GetWorld()->GetSubsystem<UVoxelLocationSubsystem>()->GetMoves());
}

void UVoxelTerrainSubsystem::RecordTravel(const FVector2D& Next, double Now, uint32 Moves)
{
	if (GenerationSampleTime < 0 || Moves != GenerationMoves)
	{
		GenerationPosition = Next;
		GenerationVelocity = FVector2D::ZeroVector;
		GenerationSampleTime = Now;
		GenerationMoves = Moves;
		GenerationRequestTime = -1;
		return;
	}
	if (Next == GenerationPosition)
	{
		if (Now - GenerationSampleTime > 0.5) { GenerationVelocity = FVector2D::ZeroVector; }
		return;
	}
	GenerationVelocity = ((Next - GenerationPosition) / FMath::Max(Now - GenerationSampleTime, 0.01)).GetClampedToMaxSize(16000.0);
	GenerationPosition = Next;
	GenerationSampleTime = Now;
}

void UVoxelTerrainSubsystem::RefreshGenerationRequests()
{
	const auto Center = PlayerChunk();
	if (!Center) { return; }
	const int32 Half = Generation->GetGenerator()->HalfSize() / Side;
	HighestLevel = Generation->GetGenerator()->Height() / Side - 1;
	TMap<FIntPoint, int64> Priorities;
	AddSquare(Priorities, *Center, ReceiveRadius(), Half, 3);
	AddSquare(Priorities, *Center, MapRadius, Half, 1);
	AddSquare(Priorities, *Center, 2, Half, 0);
	for (int32 Step = 1; Step <= 4; ++Step)
	{
		const FVector2D Ahead = GenerationPosition + GenerationVelocity * (Step * 0.75);
		AddSquare(Priorities, FIntPoint(FMath::FloorToInt(Ahead.X / Span), FMath::FloorToInt(Ahead.Y / Span)), MapRadius, Half, 2, Step);
	}
	if (SpawnColumn && !SpawnLocation) { AddSquare(Priorities, SpawnChunk(), 2, Half, 0); }
	TArray<FIntPoint> Ordered;
	Priorities.GetKeys(Ordered);
	Ordered.Sort([&Priorities](const FIntPoint& A, const FIntPoint& B) { return Priorities[A] < Priorities[B]; });
	Generation->Update(MoveTemp(Ordered), FMath::Clamp(FPlatformMisc::NumberOfCoresIncludingHyperthreads() / 2, 4, 16));
	PruneGeneratedColumns();
	RefreshDetailWork();
}

void UVoxelTerrainSubsystem::PruneGeneratedColumns()
{
	TArray<FIntPoint> Retired;
	for (const FIntPoint& Column : GeneratedColumns) { if (!Generation->IsWanted(Column)) { Retired.Add(Column); } }
	for (const FIntPoint& Column : Retired) { RetireGeneratedColumn(Column); }
}

bool UVoxelTerrainSubsystem::IsColumnEdited(const FIntPoint& Column) const
{
	const auto* Levels = StoredLevelsByColumn.Find(Column);
	if (!Levels) { return false; }
	for (int32 Level : *Levels) { if (EditedSections.Contains(FSectionKey(Column.X, Level, Column.Y))) { return true; } }
	return false;
}

void UVoxelTerrainSubsystem::CommitGeneratedColumn(FVoxelGeneratedColumn Column)
{
	const FIntPoint Position = Column.Column;
	GeneratedColumns.Add(Position);
	for (auto& Section : Column.Sections) { InstallGeneratedSection(Position, MoveTemp(Section)); }
	// Players' edits are not in the generated surfaces: those columns are scanned from what is stored.
	if (!IsColumnEdited(Position)) { ColumnSurfaces.Add(Position, MoveTemp(Column.Surfaces)); }
	else { StoreColumnSurfaces(Position); }
	const auto* Levels = StoredLevelsByColumn.Find(Position);
	if (Levels) { for (int32 Level : *Levels) { RequestMeshWithNeighbors(FSectionKey(Position.X, Level, Position.Y)); } }
	OnColumnsChanged.Broadcast(FIntRect(Position, Position + FIntPoint(1, 1)));
}

void UVoxelTerrainSubsystem::InstallGeneratedSection(const FIntPoint& Position, FVoxelGeneratedSection Section)
{
	const FSectionKey Key(Position.X, Section.Level, Position.Y);
	if (EditedSections.Contains(Key)) { return; }
	Sections.Add(Key, MoveTemp(Section.Blocks));
	if (Section.Facings.IsEmpty()) { SectionFacings.Remove(Key); }
	else { SectionFacings.Add(Key, MoveTemp(Section.Facings)); }
	if (Section.Parts.IsEmpty()) { SectionParts.Remove(Key); }
	else { SectionParts.Add(Key, MoveTemp(Section.Parts)); }
	StoredLevelsByColumn.FindOrAdd(Position).Add(Section.Level);
}

void UVoxelTerrainSubsystem::RetireGeneratedColumn(const FIntPoint& Column)
{
	RetireDetailColumn(Column);
	GeneratedColumns.Remove(Column);
	ColumnSurfaces.Remove(Column);
	if (Generation) { Generation->Release(Column); }
	const auto Levels = StoredLevelsByColumn.FindRef(Column).Array();
	for (int32 Level : Levels)
	{
		const FSectionKey Key(Column.X, Level, Column.Y);
		if (EditedSections.Contains(Key)) { continue; }
		Sections.Remove(Key);
		SectionFacings.Remove(Key);
		SectionParts.Remove(Key);
		SectionMeshes.Remove(Key);
		PendingMeshes.Remove(Key);
		if (InFlightMeshes.Contains(Key)) { ++MeshVersions.FindOrAdd(Key); }
		else { MeshVersions.Remove(Key); }
		StoredLevelsByColumn.FindChecked(Column).Remove(Level);
	}
	if (StoredLevelsByColumn.FindRef(Column).IsEmpty()) { StoredLevelsByColumn.Remove(Column); }
	OnColumnsChanged.Broadcast(FIntRect(Column, Column + FIntPoint(1, 1)));
}

void UVoxelTerrainSubsystem::ResetGeneratedTerrain()
{
	if (Generation) { Generation->Cancel(); Generation.Reset(); }
	++TerrainEpoch;
	TArray<FIntPoint> Columns;
	ChunkActors.GetKeys(Columns);
	for (const auto& Column : Columns) { RetireDetailColumn(Column); }
	CancelQueuedWork();
	Sections.Reset(); SectionFacings.Reset(); SectionParts.Reset(); EditedSections.Reset();
	StoredLevelsByColumn.Reset(); SectionMeshes.Reset(); MeshVersions.Reset();
	GeneratedColumns.Reset(); ColumnSurfaces.Reset(); WantedMeshColumns.Reset(); CollisionColumns.Reset(); DetailHeldColumns.Reset();
	SpawnColumn.Reset(); SpawnLocation.Reset();
	GenerationSampleTime = -1; GenerationRequestTime = -1; GenerationVelocity = FVector2D::ZeroVector;
	StartProblem = FText::GetEmpty();
	InitializeFirstLoad();
	OnColumnsChanged.Broadcast(FIntRect());
}

int32 UVoxelTerrainSubsystem::GenerationPending() const { return Generation ? Generation->Pending() : 0; }
int32 UVoxelTerrainSubsystem::GenerationRunning() const { return Generation ? Generation->Running() : 0; }

bool UVoxelTerrainSubsystem::AreGroundDataReady(const FIntPoint& Center) const
{
	if (!Generation || !Generation->GetGenerator()) { return false; }
	const int32 Half = Generation->GetGenerator()->HalfSize() / Side;
	for (int32 Z = FMath::Max(-Half, Center.Y - 1); Z <= FMath::Min(Half - 1, Center.Y + 1); ++Z)
	{
		for (int32 X = FMath::Max(-Half, Center.X - 1); X <= FMath::Min(Half - 1, Center.X + 1); ++X)
		{
			if (!GeneratedColumns.Contains(FIntPoint(X, Z))) { return false; }
		}
	}
	return true;
}

FIntRect UVoxelTerrainSubsystem::MapDataWindow() const
{
	if (!Generation || !Generation->GetGenerator()) { return FIntRect(); }
	const int32 Half = Generation->GetGenerator()->HalfSize();
	const FIntPoint Min(FMath::FloorToInt(GenerationPosition.X / 100.0) - 150, FMath::FloorToInt(GenerationPosition.Y / 100.0) - 150);
	return FIntRect(FIntPoint(FMath::Clamp(Min.X, -Half, Half), FMath::Clamp(Min.Y, -Half, Half)),
		FIntPoint(FMath::Clamp(Min.X + 300, -Half, Half), FMath::Clamp(Min.Y + 300, -Half, Half)));
}

int32 UVoxelTerrainSubsystem::MapKnownBlockColumns() const
{
	const FIntRect Window = MapDataWindow();
	int32 Known = 0;
	for (const auto& Column : GeneratedColumns)
	{
		const FIntPoint Low(FMath::Max(Window.Min.X, Column.X * Side), FMath::Max(Window.Min.Y, Column.Y * Side));
		const FIntPoint High(FMath::Min(Window.Max.X, (Column.X + 1) * Side), FMath::Min(Window.Max.Y, (Column.Y + 1) * Side));
		Known += FMath::Max(0, High.X - Low.X) * FMath::Max(0, High.Y - Low.Y);
	}
	return Known;
}

bool UVoxelTerrainSubsystem::IsMapDataReady() const
{
	const FIntRect Window = MapDataWindow();
	return Window.Width() > 0 && Window.Height() > 0 && MapKnownBlockColumns() == Window.Width() * Window.Height();
}
