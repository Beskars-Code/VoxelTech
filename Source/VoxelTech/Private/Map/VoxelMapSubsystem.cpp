#include "Map/VoxelMapSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "ModuleBindings/Tables/BlockPaletteTable.g.h"
#include "ModuleBindings/Tables/PlayerLocationTable.g.h"
#include "ModuleBindings/Tables/PlayerTable.g.h"
#include "ModuleBindings/Tables/SectionTable.g.h"
#include "Terrain/VoxelSectionCells.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	constexpr int32 ChunkSide = FVoxelTerrainCore::SectionBlocks;
	/** Drawing time per frame: a small share of a frame at 144 fps (6.9 ms). */
	constexpr double WorkSeconds = 0.0003;
	/** Columns drawn between two looks at the clock. */
	constexpr int32 ColumnsPerCheck = 16;
	/** A batch of work this big gets logged: a refill, or land arriving. */
	constexpr int32 LoggedBatchColumns = UVoxelMapSubsystem::Side * UVoxelMapSubsystem::Side / 2;
	/** The height of a column with no land loaded. */
	constexpr int32 UnknownHeight = MIN_int32;

	/** What a column shows from above: its top block's color (transparent where no land is loaded), the height of its
	 *  top, and how deep the water on top is (0 on land). */
	struct FColumnLook
	{
		FColor Color = FColor::Transparent;
		int32 Height = UnknownHeight;
		int32 Depth = 0;
	};

	UDbConnection* Connection(const UWorld* World)
	{
		const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
		const UVoxelConnectionSubsystem* Net = Game ? Game->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Net ? Net->GetConnection() : nullptr;
	}

	int32 FloorDiv(int32 Value, int32 Divisor)
	{
		return Value >= 0 ? Value / Divisor : -((-Value + Divisor - 1) / Divisor);
	}

	FColor ColorOf(const TArray<FColor>& Colors, uint16 Number)
	{
		return Colors.IsValidIndex(Number) ? Colors[Number] : FColor::Transparent;
	}

	FColumnLook LookAt(const UVoxelTerrainSubsystem& Terrain, const TArray<FColor>& Colors, const FIntPoint& Column)
	{
		const TOptional<FVoxelColumnSurface> Surface = Terrain.SampleColumn(Column.X, Column.Y);
		if (!Surface || FMath::Max(Surface->SolidHeight, Surface->LiquidHeight) == 0)
		{
			return {};
		}
		if (Surface->LiquidHeight > Surface->SolidHeight)
		{
			return {ColorOf(Colors, Surface->Liquid), Surface->LiquidHeight, Surface->LiquidHeight - Surface->SolidHeight};
		}
		return {ColorOf(Colors, Surface->Solid), Surface->SolidHeight, 0};
	}

	/** How many blocks a column stands above a neighbor, as far as relief counts; 0 beside a column with no land loaded. */
	int32 Rise(int32 Height, int32 Neighbor)
	{
		if (Neighbor == UnknownHeight)
		{
			return 0;
		}
		return FMath::Clamp(Height - Neighbor, -FVoxelTheme::MinimapReliefBlocks, FVoxelTheme::MinimapReliefBlocks);
	}

	FColor Scaled(const FColor& Color, float Factor)
	{
		auto Channel = [Factor](uint8 Value) { return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(Value * Factor), 0, 255)); };
		return FColor(Channel(Color.R), Channel(Color.G), Channel(Color.B));
	}

	/** A column's texel: water darker the deeper it is, land lit from the north-west by how it stands above its west and north neighbors. */
	FColor Shade(const FColumnLook& Look, int32 West, int32 North)
	{
		if (Look.Color.A == 0)
		{
			return FColor::Transparent;
		}
		if (Look.Depth > 0)
		{
			const float Deep = FMath::Min(Look.Depth, FVoxelTheme::MinimapWaterDepthBlocks) / static_cast<float>(FVoxelTheme::MinimapWaterDepthBlocks);
			return Scaled(Look.Color, FMath::Lerp(1.f, FVoxelTheme::MinimapDeepWater, Deep));
		}
		return Scaled(Look.Color, 1.f + FVoxelTheme::MinimapRelief * (Rise(Look.Height, West) + Rise(Look.Height, North)));
	}

	/** Marks Count texels along an axis from First, wrapping around at the texture's edge (Count is at most its side). */
	void MarkRun(TBitArray<>& Dirty, int32 First, int32 Count)
	{
		const int32 Wrapped = FMath::Max(First + Count - UVoxelMapSubsystem::Side, 0);
		Dirty.SetRange(First, Count - Wrapped, true);
		Dirty.SetRange(0, Wrapped, true);
	}

	/** The runs of marked texels along an axis, as (first, end). */
	void FindRuns(const TBitArray<>& Dirty, TArray<FIntPoint>& Runs)
	{
		Runs.Reset();
		for (int32 Index = 0; Index < Dirty.Num(); ++Index)
		{
			if (!Dirty[Index])
			{
				continue;
			}
			if (!Runs.IsEmpty() && Runs.Last().Y == Index)
			{
				Runs.Last().Y = Index + 1;
				continue;
			}
			Runs.Add(FIntPoint(Index, Index + 1));
		}
	}
}

bool UVoxelMapSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVoxelMapSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelMapSubsystem, STATGROUP_Tickables);
}

void UVoxelMapSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// Block colors come from the terrain's definitions, so the map starts with the terrain.
	UVoxelTerrainSubsystem* Terrain = InWorld.GetSubsystem<UVoxelTerrainSubsystem>();
	if (Terrain->GetCore())
	{
		Start();
		return;
	}
	Terrain->OnCoreReady.AddUObject(this, &UVoxelMapSubsystem::Start);
}

void UVoxelMapSubsystem::Deinitialize()
{
	if (UDbConnection* Db = Connection(GetWorld()); Db && Texture)
	{
		Db->Db->Section->OnInsert.RemoveAll(this);
		Db->Db->Section->OnUpdate.RemoveAll(this);
		Db->Db->Section->OnDelete.RemoveAll(this);
		Db->Db->PlayerLocation->OnInsert.RemoveAll(this);
		Db->Db->PlayerLocation->OnUpdate.RemoveAll(this);
		Db->Db->PlayerLocation->OnDelete.RemoveAll(this);
		Db->Db->Player->OnInsert.RemoveAll(this);
		Db->Db->Player->OnUpdate.RemoveAll(this);
		Db->Db->Player->OnDelete.RemoveAll(this);
	}
	Super::Deinitialize();
}

void UVoxelMapSubsystem::Start()
{
	UDbConnection* Db = Connection(GetWorld());
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	if (Texture || !Db || !Terrain->GetCore() || !Db->TryGetIdentity(Me))
	{
		return;
	}
	WorldId = Terrain->GetWorldId();
	ReadBlockColors(*Terrain->GetCore(), *Db);
	MakeTexture();
	ReadPlayers();
	Listen(*Db, *Terrain);
}

void UVoxelMapSubsystem::Listen(UDbConnection& Db, const UVoxelTerrainSubsystem& Terrain)
{
	Db.Db->Section->OnInsert.AddDynamic(this, &UVoxelMapSubsystem::HandleSectionInsert);
	Db.Db->Section->OnUpdate.AddDynamic(this, &UVoxelMapSubsystem::HandleSectionUpdate);
	Db.Db->Section->OnDelete.AddDynamic(this, &UVoxelMapSubsystem::HandleSectionDelete);
	Db.Db->PlayerLocation->OnInsert.AddDynamic(this, &UVoxelMapSubsystem::HandleLocationInsert);
	Db.Db->PlayerLocation->OnUpdate.AddDynamic(this, &UVoxelMapSubsystem::HandleLocationUpdate);
	Db.Db->PlayerLocation->OnDelete.AddDynamic(this, &UVoxelMapSubsystem::HandleLocationDelete);
	Db.Db->Player->OnInsert.AddDynamic(this, &UVoxelMapSubsystem::HandlePlayerInsert);
	Db.Db->Player->OnUpdate.AddDynamic(this, &UVoxelMapSubsystem::HandlePlayerUpdate);
	Db.Db->Player->OnDelete.AddDynamic(this, &UVoxelMapSubsystem::HandlePlayerDelete);
	// Sections players edited are cached before their cell arrives: only the cell's arrival makes their columns readable.
	if (UVoxelSectionCells* Cells = Terrain.GetSectionCells())
	{
		Cells->OnCellReceived.AddUObject(this, &UVoxelMapSubsystem::HandleCellReceived);
	}
}

void UVoxelMapSubsystem::ReadBlockColors(const FVoxelTerrainCore& Core, UDbConnection& Db)
{
	for (const FBlockPaletteType& Entry : Db.Db->BlockPalette->Iter())
	{
		if (BlockColors.Num() <= Entry.Number)
		{
			BlockColors.SetNumZeroed(Entry.Number + 1);
		}
		BlockColors[Entry.Number] = Core.TopColor(Entry.Number).Get(FColor::Transparent);
	}
}

void UVoxelMapSubsystem::MakeTexture()
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), TEXT("Minimap"));
	Texture = UTexture2D::CreateTransient(Side, Side, PF_B8G8R8A8, Name);
	Texture->SRGB = true;
	Texture->Filter = TF_Nearest;
	Texture->LODGroup = TEXTUREGROUP_Pixels2D;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->UpdateResource();
	Pixels.Init(FColor::Transparent, Side * Side);
	DirtyRows.Init(true, Side);
	DirtyColumns.Init(true, Side);
}

void UVoxelMapSubsystem::Tick(float DeltaTime)
{
	if (!Texture)
	{
		return;
	}
	if (const TOptional<FIntPoint> Here = PlayerColumn())
	{
		Follow(*Here);
	}
	Work();
	Upload();
}

TOptional<FIntPoint> UVoxelMapSubsystem::PlayerColumn() const
{
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Pawn)
	{
		return {};
	}
	const FVector Feet = Pawn->GetActorLocation() / FVoxelTerrainCore::BlockSize;
	return FIntPoint(FMath::FloorToInt32(Feet.X), FMath::FloorToInt32(Feet.Y));
}

void UVoxelMapSubsystem::Follow(const FIntPoint& Here)
{
	const FIntPoint NewCorner = Here - FIntPoint(Side / 2);
	if (Corner && *Corner == NewCorner)
	{
		return;
	}
	const TOptional<FIntPoint> OldCorner = Corner;
	Corner = NewCorner;
	const FIntPoint Moved = OldCorner ? NewCorner - *OldCorner : FIntPoint(Side);
	if (FMath::Max(FMath::Abs(Moved.X), FMath::Abs(Moved.Y)) >= Side)
	{
		Refill(Here);
		return;
	}
	ClipJobs();
	Reveal(*OldCorner);
}

void UVoxelMapSubsystem::Refill(const FIntPoint& Here)
{
	Waiting.Reset();
	Current.Reset();
	QueuedChunks.Reset();
	FMemory::Memzero(Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	DirtyRows.SetRange(0, Side, true);
	DirtyColumns.SetRange(0, Side, true);
	const FIntRect Area = Window();
	TArray<FIntPoint> Chunks;
	for (int32 Z = FloorDiv(Area.Min.Y, ChunkSide); Z <= FloorDiv(Area.Max.Y - 1, ChunkSide); ++Z)
	{
		for (int32 X = FloorDiv(Area.Min.X, ChunkSide); X <= FloorDiv(Area.Max.X - 1, ChunkSide); ++X)
		{
			Chunks.Add(FIntPoint(X, Z));
		}
	}
	const FIntPoint Middle(FloorDiv(Here.X, ChunkSide), FloorDiv(Here.Y, ChunkSide));
	Chunks.Sort([Middle](const FIntPoint& A, const FIntPoint& B) { return (A - Middle).SizeSquared() < (B - Middle).SizeSquared(); });
	for (const FIntPoint& Chunk : Chunks)
	{
		QueueChunk(Chunk);
	}
}

void UVoxelMapSubsystem::Reveal(const FIntPoint& OldCorner)
{
	const FIntRect Now = Window();
	FIntRect Kept(OldCorner, OldCorner + FIntPoint(Side));
	Kept.Clip(Now);
	// Columns that came in on the west or the east, the map's whole height; then rows that came in on the north or the
	// south, over the columns kept.
	QueueStrip(FIntRect(Now.Min.X, Now.Min.Y, Kept.Min.X, Now.Max.Y));
	QueueStrip(FIntRect(Kept.Max.X, Now.Min.Y, Now.Max.X, Now.Max.Y));
	QueueStrip(FIntRect(Kept.Min.X, Now.Min.Y, Kept.Max.X, Kept.Min.Y));
	QueueStrip(FIntRect(Kept.Min.X, Kept.Max.Y, Kept.Max.X, Now.Max.Y));
}

void UVoxelMapSubsystem::ClipJobs()
{
	const FIntRect Now = Window();
	for (FJob& Job : Waiting)
	{
		Clip(Job, Now);
	}
	Waiting.RemoveAll([](const FJob& Job) { return Job.Area.Area() == 0; });
	if (Current)
	{
		Clip(*Current, Now);
	}
	if (Current && Current->Area.Area() == 0)
	{
		Current.Reset();
	}
}

void UVoxelMapSubsystem::Clip(FJob& Job, const FIntRect& Now)
{
	FIntRect Kept = Job.Area;
	Kept.Clip(Now);
	if (Kept == Job.Area)
	{
		return;
	}
	// What is left of it from the row it is on, which is drawn again from its start.
	FIntRect Left(Job.Area.Min.X, FMath::Max(Job.Area.Min.Y, Job.Next.Y), Job.Area.Max.X, Job.Area.Max.Y);
	Left.Clip(Now);
	if (Left.Area() > 0)
	{
		Job = MakeJob(Left, Job.Chunk);
		return;
	}
	if (Job.Chunk)
	{
		QueuedChunks.Remove(*Job.Chunk);
	}
	Job.Area = FIntRect();
}

void UVoxelMapSubsystem::QueueChunk(const FIntPoint& Chunk)
{
	// With the column east and the row south of it, whose relief its heights change.
	FIntRect Area(Chunk * ChunkSide, Chunk * ChunkSide + FIntPoint(ChunkSide + 1));
	if (!Corner || QueuedChunks.Contains(Chunk) || !Window().Intersect(Area))
	{
		return;
	}
	Area.Clip(Window());
	QueuedChunks.Add(Chunk);
	Waiting.Add(MakeJob(Area, Chunk));
}

void UVoxelMapSubsystem::QueueStrip(const FIntRect& Area)
{
	if (Area.Width() <= 0 || Area.Height() <= 0)
	{
		return;
	}
	// Its texels still show the columns that went out on the other side: hide them until it is drawn.
	Erase(Area);
	Waiting.Add(MakeJob(Area, {}));
}

UVoxelMapSubsystem::FJob UVoxelMapSubsystem::MakeJob(const FIntRect& Area, const TOptional<FIntPoint>& Chunk)
{
	FJob Job;
	Job.Area = Area;
	Job.Next = Area.Min - FIntPoint(1);
	Job.Above.Init(UnknownHeight, Area.Width() + 1);
	Job.Row.Init(UnknownHeight, Area.Width() + 1);
	Job.Chunk = Chunk;
	return Job;
}

void UVoxelMapSubsystem::Work()
{
	if (!TakeJob())
	{
		return;
	}
	const UVoxelTerrainSubsystem& Terrain = *GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	const double Began = FPlatformTime::Seconds();
	int32 Columns = 0;
	while (TakeJob() && FPlatformTime::Seconds() - Began < WorkSeconds)
	{
		Columns += DrawSome(Terrain);
	}
	Measure(FPlatformTime::Seconds() - Began, Columns);
}

bool UVoxelMapSubsystem::TakeJob()
{
	if (Current)
	{
		return true;
	}
	if (Waiting.IsEmpty())
	{
		return false;
	}
	Current = MoveTemp(Waiting[0]);
	Waiting.RemoveAt(0);
	if (Current->Chunk)
	{
		QueuedChunks.Remove(*Current->Chunk);
	}
	return true;
}

int32 UVoxelMapSubsystem::DrawSome(const UVoxelTerrainSubsystem& Terrain)
{
	int32 Count = 0;
	for (; Count < ColumnsPerCheck && Current; ++Count)
	{
		if (Visit(*Current, Terrain))
		{
			Current.Reset();
		}
	}
	return Count;
}

bool UVoxelMapSubsystem::Visit(FJob& Job, const UVoxelTerrainSubsystem& Terrain)
{
	const FIntPoint At = Job.Next;
	const int32 Index = At.X - Job.Area.Min.X + 1;
	const FColumnLook Look = LookAt(Terrain, BlockColors, At);
	Job.Row[Index] = Look.Height;
	if (Look.Height != UnknownHeight)
	{
		++Batch.Land;
	}
	// The column west of the area and the row north of it are only read, for the relief of the first ones drawn.
	if (Index > 0 && At.Y >= Job.Area.Min.Y)
	{
		SetTexel(At, Shade(Look, Job.Row[Index - 1], Job.Above[Index]));
	}
	if (++Job.Next.X < Job.Area.Max.X)
	{
		return false;
	}
	Job.Next = FIntPoint(Job.Area.Min.X - 1, At.Y + 1);
	Swap(Job.Above, Job.Row);
	return Job.Next.Y >= Job.Area.Max.Y;
}

void UVoxelMapSubsystem::Measure(double Seconds, int32 Columns)
{
	Batch.Seconds += Seconds;
	Batch.WorstFrame = FMath::Max(Batch.WorstFrame, Seconds);
	++Batch.Frames;
	Batch.Columns += Columns;
	if (Current || !Waiting.IsEmpty())
	{
		return;
	}
	if (Batch.Columns >= LoggedBatchColumns)
	{
		UE_LOG(LogVoxelTerrain, Log, TEXT("Minimap: read %d columns (%d with land) around (%d, %d) in %.1f ms over %d frames, at most %.2f ms in one"),
			Batch.Columns, Batch.Land, Corner->X + Side / 2, Corner->Y + Side / 2, Batch.Seconds * 1000.0, Batch.Frames, Batch.WorstFrame * 1000.0);
	}
	Batch = FBatchStats();
}

void UVoxelMapSubsystem::SetTexel(const FIntPoint& Column, const FColor& Color)
{
	if (!Window().Contains(Column))
	{
		return;
	}
	const FIntPoint Texel = TexelOf(Column);
	Pixels[Texel.Y * Side + Texel.X] = Color;
	DirtyRows[Texel.Y] = true;
	DirtyColumns[Texel.X] = true;
}

void UVoxelMapSubsystem::Erase(const FIntRect& Area)
{
	const FIntPoint First = TexelOf(Area.Min);
	// Each row's texels run from First.X to the texture's edge, and the rest wrap around to its start.
	const int32 Wrapped = FMath::Max(First.X + Area.Width() - Side, 0);
	for (int32 Z = 0; Z < Area.Height(); ++Z)
	{
		FColor* Row = &Pixels[(First.Y + Z) % Side * Side];
		FMemory::Memzero(Row + First.X, sizeof(FColor) * (Area.Width() - Wrapped));
		FMemory::Memzero(Row, sizeof(FColor) * Wrapped);
	}
	MarkRun(DirtyRows, First.Y, Area.Height());
	MarkRun(DirtyColumns, First.X, Area.Width());
}

FIntPoint UVoxelMapSubsystem::TexelOf(const FIntPoint& Column)
{
	return FIntPoint((Column.X % Side + Side) % Side, (Column.Y % Side + Side) % Side);
}

void UVoxelMapSubsystem::Upload()
{
	FindRuns(DirtyRows, RowRuns);
	if (RowRuns.IsEmpty())
	{
		return;
	}
	FindRuns(DirtyColumns, ColumnRuns);
	for (const FIntPoint& Rows : RowRuns)
	{
		for (const FIntPoint& Columns : ColumnRuns)
		{
			UploadArea(FIntRect(Columns.X, Rows.X, Columns.Y, Rows.Y));
		}
	}
	DirtyRows.SetRange(0, Side, false);
	DirtyColumns.SetRange(0, Side, false);
}

void UVoxelMapSubsystem::UploadArea(const FIntRect& Texels)
{
	// The render thread reads the texels later: it gets its own copy of just this area, freed once uploaded.
	const int32 Width = Texels.Width();
	FColor* Copy = new FColor[Width * Texels.Height()];
	for (int32 Row = 0; Row < Texels.Height(); ++Row)
	{
		FMemory::Memcpy(Copy + Row * Width, &Pixels[(Texels.Min.Y + Row) * Side + Texels.Min.X], sizeof(FColor) * Width);
	}
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(Texels.Min.X, Texels.Min.Y, 0, 0, Width, Texels.Height());
	Texture->UpdateTextureRegions(0, 1, Region, Width * sizeof(FColor), sizeof(FColor), reinterpret_cast<uint8*>(Copy),
		[](uint8* Data, const FUpdateTextureRegion2D* Regions)
		{
			delete[] reinterpret_cast<FColor*>(Data);
			delete Regions;
		});
}

FIntRect UVoxelMapSubsystem::Window() const
{
	return FIntRect(*Corner, *Corner + FIntPoint(Side));
}

void UVoxelMapSubsystem::ReadPlayers()
{
	OtherPlayers.Reset();
	UDbConnection* Db = Connection(GetWorld());
	if (!Db)
	{
		return;
	}
	for (const FPlayerLocationType& Row : Db->Db->PlayerLocation->Iter())
	{
		TakeLocation(Row);
	}
}

void UVoxelMapSubsystem::TakeLocation(const FPlayerLocationType& Row)
{
	OtherPlayers.RemoveAll([&Row](const FVoxelMapPlayer& Player) { return Player.Identity == Row.Identity; });
	UDbConnection* Db = Connection(GetWorld());
	if (Db && IsShown(Row, *Db))
	{
		OtherPlayers.Add({Row.Identity, FVector2D(Row.X, Row.Z)});
	}
}

bool UVoxelMapSubsystem::IsShown(const FPlayerLocationType& Row, UDbConnection& Db) const
{
	return !(Row.Identity == Me) && Row.WorldId == WorldId && Db.Db->Player->Identity->Find(Row.Identity).Online;
}

void UVoxelMapSubsystem::HandleCellReceived(const FIntRect& Chunks)
{
	for (int32 Z = Chunks.Min.Y; Z < Chunks.Max.Y; ++Z)
	{
		for (int32 X = Chunks.Min.X; X < Chunks.Max.X; ++X)
		{
			QueueChunk(FIntPoint(X, Z));
		}
	}
}

void UVoxelMapSubsystem::HandleSectionInsert(const FEventContext& Context, const FSectionType& NewRow)
{
	if (NewRow.WorldId == WorldId)
	{
		QueueChunk(FIntPoint(NewRow.ChunkX, NewRow.ChunkZ));
	}
}

void UVoxelMapSubsystem::HandleSectionUpdate(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& NewRow)
{
	HandleSectionInsert(Context, NewRow);
}

void UVoxelMapSubsystem::HandleSectionDelete(const FEventContext& Context, const FSectionType& DeletedRow)
{
	HandleSectionInsert(Context, DeletedRow);
}

void UVoxelMapSubsystem::HandleLocationInsert(const FEventContext& Context, const FPlayerLocationType& NewRow)
{
	TakeLocation(NewRow);
}

void UVoxelMapSubsystem::HandleLocationUpdate(const FEventContext& Context, const FPlayerLocationType& OldRow, const FPlayerLocationType& NewRow)
{
	TakeLocation(NewRow);
}

void UVoxelMapSubsystem::HandleLocationDelete(const FEventContext& Context, const FPlayerLocationType& DeletedRow)
{
	OtherPlayers.RemoveAll([&DeletedRow](const FVoxelMapPlayer& Player) { return Player.Identity == DeletedRow.Identity; });
}

void UVoxelMapSubsystem::HandlePlayerInsert(const FEventContext& Context, const FPlayerType& NewRow)
{
	ReadPlayers();
}

void UVoxelMapSubsystem::HandlePlayerUpdate(const FEventContext& Context, const FPlayerType& OldRow, const FPlayerType& NewRow)
{
	ReadPlayers();
}

void UVoxelMapSubsystem::HandlePlayerDelete(const FEventContext& Context, const FPlayerType& DeletedRow)
{
	ReadPlayers();
}
