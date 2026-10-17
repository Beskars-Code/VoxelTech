#include "Terrain/VoxelSectionCells.h"

#include "Algo/Count.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	/** Chunk columns along a cell's side. */
	constexpr int32 CellChunks = 8;
	/** How many chunk columns past every square a cell stays subscribed. */
	constexpr int32 KeepChunks = 8;
	/** At most this many cells wait for the server at once, so their arrivals (about 60 ms each) land in different frames. */
	constexpr int32 MostWaitingCells = 2;

	/** The cell holding a chunk column coordinate, rounding down for negative ones. */
	int32 CellOf(int32 Chunk)
	{
		return Chunk >= 0 ? Chunk / CellChunks : (Chunk - CellChunks + 1) / CellChunks;
	}

	/** The cells (x, z) from First to Last, both included. */
	struct FCellRange
	{
		FIntPoint First;
		FIntPoint Last;
	};

	/** The cells touching a square grown by Grow columns. */
	FCellRange CellsOf(const FVoxelChunkSquare& Square, int32 Grow)
	{
		const int32 Reach = Square.Radius + Grow;
		return {FIntPoint(CellOf(Square.Center.X - Reach), CellOf(Square.Center.Y - Reach)),
			FIntPoint(CellOf(Square.Center.X + Reach), CellOf(Square.Center.Y + Reach))};
	}

	/** The cells touching any square grown by Grow columns. */
	TSet<FIntPoint> CellsTouching(const TArray<FVoxelChunkSquare>& Squares, int32 Grow)
	{
		TSet<FIntPoint> Touched;
		for (const FVoxelChunkSquare& Square : Squares)
		{
			const FCellRange Range = CellsOf(Square, Grow);
			for (int32 Z = Range.First.Y; Z <= Range.Last.Y; ++Z)
			{
				for (int32 X = Range.First.X; X <= Range.Last.X; ++X) { Touched.Add(FIntPoint(X, Z)); }
			}
		}
		return Touched;
	}

	/** The squared distance, in chunk columns, from a cell's middle to the nearest square's center. */
	int64 DistanceToNearest(const FIntPoint& Cell, const TArray<FVoxelChunkSquare>& Squares)
	{
		int64 Nearest = TNumericLimits<int64>::Max();
		for (const FVoxelChunkSquare& Square : Squares)
		{
			const int64 X = static_cast<int64>(Cell.X) * CellChunks + CellChunks / 2 - Square.Center.X;
			const int64 Z = static_cast<int64>(Cell.Y) * CellChunks + CellChunks / 2 - Square.Center.Y;
			Nearest = FMath::Min(Nearest, X * X + Z * Z);
		}
		return Nearest;
	}

	int32 LargestRadius(const TArray<FVoxelChunkSquare>& Squares)
	{
		int32 Largest = 0;
		for (const FVoxelChunkSquare& Square : Squares) { Largest = FMath::Max(Largest, Square.Radius); }
		return Largest;
	}
}

void UVoxelSectionCells::Start(UDbConnection* InConnection, uint32 InWorldId)
{
	Connection = InConnection;
	WorldId = InWorldId;
}

void UVoxelSectionCells::Follow(const TArray<FVoxelChunkSquare>& Squares)
{
	const int32 Removed = EndCellsOutside(CellsTouching(Squares, KeepChunks));
	const int32 Added = SubscribeMissing(Squares);
	if (Added == 0 && Removed == 0) { return; }
	UE_LOG(LogVoxelTerrain, Log, TEXT("Section cells: %d subscribed, %d added, %d removed, radius %d chunks"),
		Cells.Num(), Added, Removed, LargestRadius(Squares));
}

bool UVoxelSectionCells::IsReceived(const FVoxelChunkSquare& Square) const
{
	const FCellRange Range = CellsOf(Square, 0);
	for (int32 Z = Range.First.Y; Z <= Range.Last.Y; ++Z)
	{
		for (int32 X = Range.First.X; X <= Range.Last.X; ++X)
		{
			const TObjectPtr<USubscriptionHandle>* Handle = Cells.Find(FIntPoint(X, Z));
			if (!Handle || !(*Handle)->IsActive()) { return false; }
		}
	}
	return true;
}

void UVoxelSectionCells::Stop()
{
	EndCellsOutside({});
}

int32 UVoxelSectionCells::SubscribeMissing(const TArray<FVoxelChunkSquare>& Squares)
{
	TArray<FIntPoint> Missing = CellsTouching(Squares, 0).Array();
	Missing.RemoveAll([this](const FIntPoint& Cell)
	{
		const TObjectPtr<USubscriptionHandle>* Handle = Cells.Find(Cell);
		return Handle && !(*Handle)->IsEnded();
	});
	Missing.Sort([&Squares](const FIntPoint& A, const FIntPoint& B) { return DistanceToNearest(A, Squares) < DistanceToNearest(B, Squares); });
	const int32 Waiting = static_cast<int32>(Algo::CountIf(Cells, [](const auto& Pair) { return !Pair.Value->IsActive() && !Pair.Value->IsEnded(); }));
	const int32 Added = FMath::Clamp(MostWaitingCells - Waiting, 0, Missing.Num());
	for (int32 Index = 0; Index < Added; ++Index) { Subscribe(Missing[Index]); }
	return Added;
}

void UVoxelSectionCells::Subscribe(const FIntPoint& Cell)
{
	FOnSubscriptionApplied Applied;
	BIND_DELEGATE_SAFE(Applied, this, UVoxelSectionCells, HandleApplied);
	FOnSubscriptionError Failed;
	BIND_DELEGATE_SAFE(Failed, this, UVoxelSectionCells, HandleError);
	const TArray<FString> Queries = {CellQuery(Cell)};
	ArrivedCells.Remove(Cell);
	Cells.Add(Cell, Connection->SubscriptionBuilder()->OnApplied(Applied)->OnError(Failed)->Subscribe(Queries));
}

int32 UVoxelSectionCells::EndCellsOutside(const TSet<FIntPoint>& Kept)
{
	TArray<FIntPoint> Outside;
	for (const TPair<FIntPoint, TObjectPtr<USubscriptionHandle>>& Pair : Cells)
	{
		if (!Kept.Contains(Pair.Key)) { Outside.Add(Pair.Key); }
	}
	for (const FIntPoint& Cell : Outside)
	{
		USubscriptionHandle* Handle = Cells.FindAndRemoveChecked(Cell);
		ArrivedCells.Remove(Cell);
		// A cell whose subscription failed has ended already.
		if (!Handle->IsEnded()) { Handle->Unsubscribe(); }
	}
	return Outside.Num();
}

FString UVoxelSectionCells::CellQuery(const FIntPoint& Cell) const
{
	const FIntPoint First = Cell * CellChunks;
	const FIntPoint Last = First + FIntPoint(CellChunks - 1, CellChunks - 1);
	const std::string Sql = FQueryBuilder().From.Section().Where([this, &First, &Last](const FSectionCols& Section)
	{
		return Section.WorldId.Eq(WorldId)
			.And(Section.ChunkX.Gte(First.X)).And(Section.ChunkX.Lte(Last.X))
			.And(Section.ChunkZ.Gte(First.Y)).And(Section.ChunkZ.Lte(Last.Y));
	}).into_sql();
	return FString(UTF8_TO_TCHAR(Sql.c_str()));
}

void UVoxelSectionCells::HandleApplied(FSubscriptionEventContext Context)
{
	const int32 Received = static_cast<int32>(Algo::CountIf(Cells, [](const auto& Pair) { return Pair.Value->IsActive(); }));
	UE_LOG(LogVoxelTerrain, Verbose, TEXT("Section cell received: %d of %d"), Received, Cells.Num());
	TellArrivedCells();
	OnReceived.Broadcast();
}

void UVoxelSectionCells::TellArrivedCells()
{
	for (const TPair<FIntPoint, TObjectPtr<USubscriptionHandle>>& Pair : Cells)
	{
		if (Pair.Value->IsActive() && !ArrivedCells.Contains(Pair.Key))
		{
			ArrivedCells.Add(Pair.Key);
			OnCellReceived.Broadcast(FIntRect(Pair.Key * CellChunks, (Pair.Key + FIntPoint(1)) * CellChunks));
		}
	}
}

void UVoxelSectionCells::HandleError(FErrorContext Context)
{
	UE_LOG(LogVoxelTerrain, Warning, TEXT("Section cell failed, subscribing it again at the next refresh: %s"), *Context.Error);
}
