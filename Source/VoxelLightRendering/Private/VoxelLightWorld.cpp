#include "VoxelLightWorld.h"

#include "Algo/Count.h"
#include "FarTops/VoxelLightFarTops.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Render/VoxelLightExtension.h"
#include "Render/VoxelLightScene.h"
#include "RenderingThread.h"
#include "SceneViewExtension.h"
#include "VoxelLightBatch.h"

using namespace VoxelLightLayout;

DEFINE_LOG_CATEGORY_STATIC(LogVoxelLight, Log, All);

namespace
{
	/** Sections and columns read per frame at most, nearest first: a teleport fills the windows over a few frames. */
	constexpr int32 SectionsPerFrame = 256;
	constexpr int32 ColumnsPerFrame = 256;
	/** 64 slots took 0.13 ms of GPU time (RTX 5080). A changed slot spreads with the 26 around it, so 216 is 8 of them
	 *  apart, or many more side by side (a window filling after a teleport shares most neighbors). */
	TAutoConsoleVariable<int32> CVarSpreadBudget(TEXT("voxel.Light.SpreadBudget"), 216,
		TEXT("Slots (sections of the light window) whose light is spread again per frame at most, nearest the camera first. "
			 "A changed slot always spreads together with the 26 around it."));
	const FIntVector NoSection(MAX_int32);
	const FIntPoint NoColumn(MAX_int32);
	constexpr int32 GroupSlots = 27;

	int32 SlotIndex(const FIntVector& Slot)
	{
		return Slot.X + WindowSections * (Slot.Y + WindowSections * Slot.Z);
	}

	int32 SlotOf(const FIntVector& Key)
	{
		return SlotIndex(Wrap(Key, WindowSections));
	}

	int32 ColumnIndex(const FIntPoint& Slot)
	{
		return Slot.X + HeightColumns * Slot.Y;
	}

	FIntPoint ColumnSlot(const FIntPoint& Chunk)
	{
		return FIntPoint(Wrap(Chunk.X, HeightColumns), Wrap(Chunk.Y, HeightColumns));
	}

	int64 DistanceSquared(const FIntVector& A, const FIntVector& B)
	{
		const FIntVector D = A - B;
		return int64(D.X) * D.X + int64(D.Y) * D.Y + int64(D.Z) * D.Z;
	}

	int64 DistanceSquared(const FIntPoint& A, const FIntPoint& B)
	{
		const FIntPoint D = A - B;
		return int64(D.X) * D.X + int64(D.Y) * D.Y;
	}

	template <typename KeyType>
	TArray<KeyType> Nearest(const TSet<KeyType>& Keys, const KeyType& Center)
	{
		TArray<KeyType> Order = Keys.Array();
		Order.Sort([&Center](const KeyType& A, const KeyType& B) { return DistanceSquared(A, Center) < DistanceSquared(B, Center); });
		return Order;
	}

	/** Every section key of a window of Side sections from Min. */
	template <typename FunctionType>
	void ForEachKey(const FIntVector& Min, int32 Side, FunctionType&& Visit)
	{
		for (int32 Z = 0; Z < Side; ++Z)
		{
			for (int32 Y = 0; Y < Side; ++Y)
			{
				for (int32 X = 0; X < Side; ++X) { Visit(Min + FIntVector(X, Y, Z)); }
			}
		}
	}

	/** A key and the 26 around it. */
	template <typename FunctionType>
	void ForEachAround(const FIntVector& Key, FunctionType&& Visit)
	{
		ForEachKey(Key - FIntVector(1), 3, Visit);
	}

	/** Every chunk column of a window of Side columns from Min. */
	template <typename FunctionType>
	void ForEachChunk(const FIntPoint& Min, int32 Side, FunctionType&& Visit)
	{
		for (int32 Z = 0; Z < Side; ++Z)
		{
			for (int32 X = 0; X < Side; ++X) { Visit(Min + FIntPoint(X, Z)); }
		}
	}

	/** Unreal's X, Y, Z are the blocks' x, z and height. */
	FVector ToBlockAxes(const FVector& Unreal)
	{
		return FVector(Unreal.X, Unreal.Z, Unreal.Y);
	}

	/** Packs one caster for the shadow pass when its box reaches the caster grid (VoxelLightCasters.usf). */
	bool PackCaster(const FVoxelLightCaster& Caster, const FMatrix& WorldToWindow, const FBox& Grid, FVoxelLightFrame& Frame)
	{
		const FMatrix ToWindow = Caster.ToWorld * WorldToWindow;
		const FBox Local(FVector(Caster.Bounds.Min), FVector(Caster.Bounds.Max));
		const FBox Around = Local.TransformBy(ToWindow);
		if (!Around.Intersect(Grid)) { return false; }
		// The shadow pass turns rays into the part's own space, where the box is axis aligned.
		const FMatrix FromWindow = ToWindow.Inverse();
		for (int32 Row = 0; Row < 3; ++Row)
		{
			Frame.Casters.Add(FVector4f(FromWindow.M[0][Row], FromWindow.M[1][Row], FromWindow.M[2][Row], FromWindow.M[3][Row]));
		}
		Frame.Casters.Add(FVector4f(FVector3f(Local.Min), 0.f));
		Frame.Casters.Add(FVector4f(FVector3f(Local.Max), 0.f));
		Frame.Casters.Add(FVector4f(FVector3f(Around.Min), 0.f));
		Frame.Casters.Add(FVector4f(FVector3f(Around.Max), 0.f));
		Frame.CasterTop = FMath::Max(Frame.CasterTop, static_cast<float>(Around.Max.Y));
		return true;
	}
}

/** One frame's batch while it is gathered: each slot written once (the last write wins), each dirty slot once. */
struct FVoxelLightBatchBuilder
{
	FVoxelLightBatch Batch;
	TMap<int32, int32> SectionEntries;
	TMap<int32, int32> ColumnEntries;
	TSet<int32> Reset;
	TSet<int32> Spread;

	void SetSection(const FIntVector& Slot, int32 Data)
	{
		const FIntVector4 Entry(Slot.X * SectionSide, Slot.Y * SectionSide, Slot.Z * SectionSide, Data);
		if (const int32* Existing = SectionEntries.Find(SlotIndex(Slot))) { Batch.Sections[*Existing] = Entry; }
		else { SectionEntries.Add(SlotIndex(Slot), Batch.Sections.Add(Entry)); }
	}

	void SetColumn(const FIntPoint& Slot, int32 Data)
	{
		const FIntVector4 Entry(Slot.X * SectionSide, Slot.Y * SectionSide, 0, Data);
		if (const int32* Existing = ColumnEntries.Find(ColumnIndex(Slot))) { Batch.Columns[*Existing] = Entry; }
		else { ColumnEntries.Add(ColumnIndex(Slot), Batch.Columns.Add(Entry)); }
	}

	FVoxelLightBatch Finish()
	{
		for (int32 Slot : Reset) { Batch.ResetSlots.Add(static_cast<uint32>(Slot)); }
		for (int32 Slot : Spread) { Batch.DirtySlots.Add(static_cast<uint32>(Slot)); }
		return MoveTemp(Batch);
	}
};

FVoxelLightWorld::FVoxelLightWorld(UWorld& World)
	: Scene(MakeShared<FVoxelLightScene, ESPMode::ThreadSafe>())
	, FarTops(MakeUnique<FVoxelLightFarTops>())
{
	Extension = FSceneViewExtensions::NewExtension<FVoxelLightExtension>(&World, Scene.ToSharedRef());
	SlotKeys.Init(NoSection, WindowSlots);
	ColumnKeys.Init(NoColumn, HeightColumns * HeightColumns);
	ColumnTops.Init(0, HeightColumns * HeightColumns);
}

FVoxelLightWorld::~FVoxelLightWorld()
{
	Extension.Reset();
	// The GPU memory belongs to the render thread: let go of it there.
	ENQUEUE_RENDER_COMMAND(VoxelLightRelease)([Released = MoveTemp(Scene)](FRHICommandListImmediate&) mutable
	{
		Released->Release();
		Released.Reset();
	});
}

void FVoxelLightWorld::SetBlocks(TArray<FVoxelLightBlock> Blocks)
{
	NewBlocks = MoveTemp(Blocks);
}

void FVoxelLightWorld::SetParams(const FVoxelLightParams& InParams)
{
	Params = InParams;
}

void FVoxelLightWorld::SetCasters(TArray<FVoxelLightCaster> InCasters)
{
	Casters = MoveTemp(InCasters);
}

void FVoxelLightWorld::MarkSectionChanged(const FIntVector& Key)
{
	if (bWindowValid && InWindow(Key)) { PendingSections.Add(Key); }
}

void FVoxelLightWorld::MarkColumnChanged(const FIntPoint& Chunk)
{
	if (bHeightWindowValid && InHeightWindow(Chunk)) { PendingColumns.Add(Chunk); }
	if (!bWindowValid) { return; }
	for (int32 Level = 0; Level < WindowSections; ++Level)
	{
		MarkSectionChanged(FIntVector(Chunk.X, WindowMin.Y + Level, Chunk.Y));
	}
}

void FVoxelLightWorld::MarkFarChanged(const FIntRect& Blocks)
{
	FarTops->MarkChanged(Blocks);
}

void FVoxelLightWorld::SetPlanet(float RadiusBlocks, float FlatBlocks)
{
	Planet = FVector2f(FMath::Max(RadiusBlocks, 0.f), FMath::Max(FlatBlocks, 0.f));
}

void FVoxelLightWorld::Reset()
{
	FarTops->Reset();
	bWindowValid = false;
	bHeightWindowValid = false;
	SlotKeys.Init(NoSection, WindowSlots);
	ColumnKeys.Init(NoColumn, HeightColumns * HeightColumns);
	ColumnTops.Init(0, HeightColumns * HeightColumns);
	PendingSections.Reset();
	PendingColumns.Reset();
	ChangedSlots.Reset();
}

void FVoxelLightWorld::Update(const FVector& CameraLocation, const IVoxelLightSource& Source)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelLight_Update);
	const FVector CameraBlocks = ToBlockAxes(CameraLocation) / 100.0;
	const FIntVector CameraSection(FMath::FloorToInt32(CameraBlocks.X / SectionSide), FMath::FloorToInt32(CameraBlocks.Y / SectionSide),
		FMath::FloorToInt32(CameraBlocks.Z / SectionSide));
	const FIntPoint CameraChunk(CameraSection.X, CameraSection.Z);
	FVoxelLightBatchBuilder Builder;
	MoveWindow(CameraSection, Builder);
	MoveHeightWindow(CameraChunk, Builder);
	TakeNewBlocks(Builder);
	ReadColumns(CameraChunk, Source, Builder);
	ReadSections(CameraSection, Source, Builder);
	PickSpread(CameraSection, Builder);
	FarTops->Update(CameraBlocks, Source, Builder.Batch);

	FVoxelLightFrame Frame;
	Frame.WindowMinBlock = WindowMin * SectionSide;
	Frame.HeightMinBlock = HeightMin * SectionSide;
	Frame.MaxTop = MaxTop();
	FarTops->Describe(Frame);
	Frame.Planet = Planet;
	Frame.Params = Params;
	PackCasters(CameraBlocks, Frame);
	ENQUEUE_RENDER_COMMAND(VoxelLightUpdate)([Target = Scene, Batch = Builder.Finish(), Frame](FRHICommandListImmediate&) mutable
	{
		Target->Enqueue(MoveTemp(Batch), Frame);
	});
}

void FVoxelLightWorld::TakeNewBlocks(FVoxelLightBatchBuilder& Builder)
{
	if (!NewBlocks) { return; }
	TArray<uint32>& Words = Builder.Batch.Blocks.Emplace();
	Words.SetNumUninitialized(NewBlocks->Num() * BlockWords);
	FMemory::Memcpy(Words.GetData(), NewBlocks->GetData(), NewBlocks->Num() * sizeof(FVoxelLightBlock));
	NewBlocks.Reset();
	// Every block may take light differently now.
	ForEachKey(WindowMin, WindowSections, [this, &Builder](const FIntVector& Key) { MarkChanged(Key, Builder); });
}

void FVoxelLightWorld::MoveWindow(const FIntVector& CameraSection, FVoxelLightBatchBuilder& Builder)
{
	const FIntVector Min = CameraSection - FIntVector(WindowSections / 2);
	if (bWindowValid && Min == WindowMin) { return; }
	const FIntVector OldMin = WindowMin;
	const bool bHadWindow = bWindowValid;
	WindowMin = Min;
	bWindowValid = true;
	ForEachKey(Min, WindowSections, [this, &Builder](const FIntVector& Key) { TakeSlot(Key, Builder); });
	for (auto It = PendingSections.CreateIterator(); It; ++It)
	{
		if (!InWindow(*It)) { It.RemoveCurrent(); }
	}
	if (bHadWindow) { MarkTrailingSlots(OldMin, Builder); }
}

void FVoxelLightWorld::TakeSlot(const FIntVector& Key, FVoxelLightBatchBuilder& Builder)
{
	FIntVector& Held = SlotKeys[SlotOf(Key)];
	if (Held == Key) { return; }
	Held = Key;
	Builder.SetSection(Wrap(Key, WindowSections), -1);
	MarkChanged(Key, Builder);
	PendingSections.Add(Key);
}

void FVoxelLightWorld::MarkTrailingSlots(const FIntVector& OldMin, FVoxelLightBatchBuilder& Builder)
{
	// After a jump past the old window every slot holds a new section and starts over anyway.
	const FIntVector Moved = WindowMin - OldMin;
	if (FMath::Max3(FMath::Abs(Moved.X), FMath::Abs(Moved.Y), FMath::Abs(Moved.Z)) >= WindowSections) { return; }
	// Their light came partly from sections now outside the window, which the shaders read as the far fallback.
	ForEachKey(OldMin, WindowSections, [this, &Builder](const FIntVector& Old)
	{
		if (InWindow(Old)) { return; }
		ForEachAround(Old, [this, &Builder](const FIntVector& Near) { if (InWindow(Near)) { MarkChanged(Near, Builder); } });
	});
}

void FVoxelLightWorld::MoveHeightWindow(const FIntPoint& CameraChunk, FVoxelLightBatchBuilder& Builder)
{
	const FIntPoint Min = CameraChunk - FIntPoint(HeightColumns / 2);
	if (bHeightWindowValid && Min == HeightMin) { return; }
	HeightMin = Min;
	bHeightWindowValid = true;
	ForEachChunk(Min, HeightColumns, [this, &Builder](const FIntPoint& Chunk)
	{
		const FIntPoint Slot = ColumnSlot(Chunk);
		FIntPoint& Held = ColumnKeys[ColumnIndex(Slot)];
		if (Held == Chunk) { return; }
		Held = Chunk;
		ColumnTops[ColumnIndex(Slot)] = 0;
		Builder.SetColumn(Slot, -1);
		PendingColumns.Add(Chunk);
	});
	for (auto It = PendingColumns.CreateIterator(); It; ++It)
	{
		if (!InHeightWindow(*It)) { It.RemoveCurrent(); }
	}
}

void FVoxelLightWorld::ReadColumns(const FIntPoint& CameraChunk, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder)
{
	if (PendingColumns.IsEmpty()) { return; }
	const TArray<FIntPoint> Order = Nearest(PendingColumns, CameraChunk);
	for (int32 Index = 0; Index < FMath::Min(Order.Num(), ColumnsPerFrame); ++Index)
	{
		ReadColumn(Order[Index], Source, Builder);
	}
}

void FVoxelLightWorld::ReadColumn(const FIntPoint& Chunk, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder)
{
	PendingColumns.Remove(Chunk);
	const FIntPoint Slot = ColumnSlot(Chunk);
	uint16& Highest = ColumnTops[ColumnIndex(Slot)];
	Highest = 0;
	TArray<FVoxelLightTops> Tops;
	if (Source.ReadTops(Chunk, Tops) && Tops.Num() == ColumnWords)
	{
		const int32 Data = Builder.Batch.ColumnData.Num() / ColumnWords;
		Builder.Batch.ColumnData.AddUninitialized(ColumnWords);
		FMemory::Memcpy(&Builder.Batch.ColumnData[Data * ColumnWords], Tops.GetData(), Tops.Num() * sizeof(FVoxelLightTops));
		Builder.SetColumn(Slot, Data);
		for (const FVoxelLightTops& Top : Tops) { Highest = FMath::Max(Highest, Top.Sky); }
	}
	else
	{
		Builder.SetColumn(Slot, -1);
	}
	MarkColumnSlots(Chunk, Builder);
}

void FVoxelLightWorld::MarkColumnSlots(const FIntPoint& Chunk, FVoxelLightBatchBuilder& Builder)
{
	if (!bWindowValid) { return; }
	// Where the sky shines straight down changed at every height of the column; the slots beside it spread with them.
	for (int32 Level = 0; Level < WindowSections; ++Level)
	{
		const FIntVector Key(Chunk.X, WindowMin.Y + Level, Chunk.Y);
		if (InWindow(Key)) { MarkChanged(Key, Builder); }
	}
}

void FVoxelLightWorld::ReadSections(const FIntVector& CameraSection, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder)
{
	if (PendingSections.IsEmpty()) { return; }
	const TArray<FIntVector> Order = Nearest(PendingSections, CameraSection);
	for (int32 Index = 0; Index < FMath::Min(Order.Num(), SectionsPerFrame); ++Index)
	{
		ReadSection(Order[Index], Source, Builder);
	}
}

void FVoxelLightWorld::ReadSection(const FIntVector& Key, const IVoxelLightSource& Source, FVoxelLightBatchBuilder& Builder)
{
	PendingSections.Remove(Key);
	const FIntVector Slot = Wrap(Key, WindowSections);
	TArray<uint16> Blocks;
	if (Source.ReadSection(Key, Blocks) && Blocks.Num() == SectionCells)
	{
		const int32 Data = Builder.Batch.SectionData.Num() / SectionWords;
		Builder.Batch.SectionData.AddZeroed(SectionWords);
		FMemory::Memcpy(&Builder.Batch.SectionData[Data * SectionWords], Blocks.GetData(), Blocks.Num() * sizeof(uint16));
		Builder.SetSection(Slot, Data);
	}
	else
	{
		Builder.SetSection(Slot, -1);
	}
	MarkChanged(Key, Builder);
}

bool FVoxelLightWorld::InWindow(const FIntVector& Key) const
{
	const FIntVector Relative = Key - WindowMin;
	return FMath::Min3(Relative.X, Relative.Y, Relative.Z) >= 0 && FMath::Max3(Relative.X, Relative.Y, Relative.Z) < WindowSections;
}

bool FVoxelLightWorld::InHeightWindow(const FIntPoint& Chunk) const
{
	const FIntPoint Relative = Chunk - HeightMin;
	return FMath::Min(Relative.X, Relative.Y) >= 0 && FMath::Max(Relative.X, Relative.Y) < HeightColumns;
}

void FVoxelLightWorld::MarkChanged(const FIntVector& Key, FVoxelLightBatchBuilder& Builder)
{
	const int32 Slot = SlotOf(Key);
	ChangedSlots.Add(Slot);
	Builder.Reset.Add(Slot);
}

void FVoxelLightWorld::PickSpread(const FIntVector& CameraSection, FVoxelLightBatchBuilder& Builder)
{
	if (!ChangedSlots.IsEmpty())
	{
		const int32 Budget = FMath::Max(CVarSpreadBudget.GetValueOnGameThread(), GroupSlots);
		for (const int32 Slot : ChangedByDistance(CameraSection))
		{
			if (!QueueSpread(Slot, Budget, Builder)) { break; }
			ChangedSlots.Remove(Slot);
		}
	}
	ReportSpread(Builder.Spread.Num());
}

TArray<int32> FVoxelLightWorld::ChangedByDistance(const FIntVector& CameraSection) const
{
	TArray<TPair<int64, int32>> Waiting;
	Waiting.Reserve(ChangedSlots.Num());
	for (const int32 Slot : ChangedSlots) { Waiting.Emplace(DistanceSquared(SlotKeys[Slot], CameraSection), Slot); }
	Waiting.Sort([](const TPair<int64, int32>& A, const TPair<int64, int32>& B) { return A.Key < B.Key; });
	TArray<int32> Order;
	Order.Reserve(Waiting.Num());
	for (const TPair<int64, int32>& Entry : Waiting) { Order.Add(Entry.Value); }
	return Order;
}

bool FVoxelLightWorld::QueueSpread(int32 Slot, int32 Budget, FVoxelLightBatchBuilder& Builder) const
{
	TArray<int32, TInlineAllocator<GroupSlots>> Group;
	ForEachAround(SlotKeys[Slot], [this, &Group](const FIntVector& Near) { if (InWindow(Near)) { Group.Add(SlotOf(Near)); } });
	const int32 New = Algo::CountIf(Group, [&Builder](int32 Member) { return !Builder.Spread.Contains(Member); });
	// The first group always goes, so a budget smaller than a group still makes progress.
	if (!Builder.Spread.IsEmpty() && Builder.Spread.Num() + New > Budget) { return false; }
	Builder.Spread.Append(Group);
	return true;
}

void FVoxelLightWorld::ReportSpread(int32 Spread)
{
	SpreadThisSecond += Spread;
	MostInFrame = FMath::Max(MostInFrame, Spread);
	const double Now = FPlatformTime::Seconds();
	if (Now - SecondStart < 1.0) { return; }
	if (SpreadThisSecond > 0)
	{
		UE_LOG(LogVoxelLight, Log, TEXT("Light: spread %d slots in the last second, at most %d in a frame; %d changed slots waiting"),
			SpreadThisSecond, MostInFrame, ChangedSlots.Num());
	}
	SpreadThisSecond = 0;
	MostInFrame = 0;
	SecondStart = Now;
}

int32 FVoxelLightWorld::MaxTop() const
{
	uint16 Highest = 0;
	for (const uint16 Top : ColumnTops) { Highest = FMath::Max(Highest, Top); }
	return Highest;
}

void FVoxelLightWorld::PackCasters(const FVector& CameraBlocks, FVoxelLightFrame& Frame) const
{
	if (Casters.IsEmpty() || !bWindowValid) { return; }
	const FVector Window(WindowMin * SectionSide);
	// Unreal centimeters to blocks from the block window's corner: Unreal's X, Y, Z are the blocks' x, z and height.
	const FMatrix WorldToWindow(FPlane(0.01, 0, 0, 0), FPlane(0, 0, 0.01, 0), FPlane(0, 0.01, 0, 0), FPlane(-Window.X, -Window.Y, -Window.Z, 1));
	const FVector Camera = CameraBlocks - Window;
	const int32 Reach = CasterGridCells * CasterCellBlocks;
	const FVector Low = Camera - FVector(Reach / 2.0);
	Frame.CasterGridMin = FIntVector(FMath::FloorToInt32(Low.X / CasterCellBlocks), FMath::FloorToInt32(Low.Y / CasterCellBlocks),
		FMath::FloorToInt32(Low.Z / CasterCellBlocks)) * CasterCellBlocks;
	const FBox Grid(FVector(Frame.CasterGridMin), FVector(Frame.CasterGridMin) + FVector(static_cast<double>(Reach)));
	Frame.CasterTop = -UE_BIG_NUMBER;
	int32 Count = 0;
	for (int32 Index = 0; Index < Casters.Num() && Count < MaxCasters; ++Index)
	{
		Count += PackCaster(Casters[Index], WorldToWindow, Grid, Frame) ? 1 : 0;
	}
}
