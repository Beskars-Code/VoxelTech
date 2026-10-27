#include "Horizon/Rendering/VoxelHorizonGpuTiles.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Algo/BinarySearch.h"
#include "Misc/ScopeLock.h"
#include "RHICommandList.h"
#include "SceneView.h"
#include "Visibility/VoxelHorizonVisibility.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	constexpr int64 QuadBytes = sizeof(FVoxelHorizonQuad);
	constexpr int64 SurfaceBytes = sizeof(FVoxelHorizonSurface);
	constexpr int64 SlotBytes = QuadBytes + SurfaceBytes;
	/** A million parallel quad/surface slots start at 24 MiB and double when full. */
	constexpr int64 FirstCapacity = 1024 * 1024;

	FBufferRHIRef GrowBuffer(FRHICommandListImmediate& Commands, const TCHAR* Name, FBufferRHIRef Previous,
		int64 OldSlots, int64 NewSlots, int64 Stride)
	{
		const FRHIBufferCreateDesc Desc = FRHIBufferCreateDesc::Create(Name, static_cast<uint32>(NewSlots * Stride), 0,
			EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource).SetInitialState(ERHIAccess::CopyDest).SetInitActionNone();
		FBufferRHIRef Buffer = Commands.CreateBuffer(Desc);
		if (Previous)
		{
			Commands.Transition(FRHITransitionInfo(Previous, ERHIAccess::SRVMask, ERHIAccess::CopySrc));
			Commands.CopyBufferRegion(Buffer, 0, Previous, 0, OldSlots * Stride);
			Commands.Transition(FRHITransitionInfo(Previous, ERHIAccess::CopySrc, ERHIAccess::SRVMask));
		}
		Commands.Transition(FRHITransitionInfo(Buffer, ERHIAccess::CopyDest, ERHIAccess::SRVMask));
		return Buffer;
	}

	FShaderResourceViewRHIRef TypedView(FRHICommandListBase& Commands, FBufferRHIRef Buffer, EPixelFormat Format)
	{
		return Commands.CreateShaderResourceView(Buffer,
			FRHIViewDesc::CreateBufferSRV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(Format));
	}

	void AddCandidates(TArray<FUintVector4>& Out, int64 First, uint32 Count, int64 Header, uint32 Node, uint32 Bucket)
	{
		for (uint32 Done = 0; Done < Count; Done += VoxelHorizonDraw::PieceQuads)
		{
			const uint32 Quads = FMath::Min(Count - Done, VoxelHorizonDraw::PieceQuads);
			Out.Add(FUintVector4(static_cast<uint32>(First + Done),
				static_cast<uint32>(Header) | (Quads - 1) << VoxelHorizonDraw::PieceCountShift, Node, Bucket));
		}
	}

	void AddPieces(TArray<uint32>& Out, int64 First, uint32 Count, int64 Header)
	{
		for (uint32 Done = 0; Done < Count; Done += VoxelHorizonDraw::PieceQuads)
		{
			const uint32 Quads = FMath::Min(Count - Done, VoxelHorizonDraw::PieceQuads);
			Out.Add(static_cast<uint32>(First + Done));
			Out.Add(static_cast<uint32>(Header) | (Quads - 1) << VoxelHorizonDraw::PieceCountShift);
		}
	}

	/** Whether the frustum shows the box over Min..Max (east, south) between heights Low and High, all in blocks. */
	bool Visible(const FConvexVolume& Frustum, const FVector2D& Min, const FVector2D& Max, double Low, double High)
	{
		const FVector BoxMin(Min.X * 100.0, Min.Y * 100.0, Low * 100.0);
		const FVector BoxMax(Max.X * 100.0, Max.Y * 100.0, High * 100.0);
		return Frustum.IntersectBox((BoxMin + BoxMax) * 0.5, (BoxMax - BoxMin) * 0.5);
	}

	/** Whichever of Low and High lies farther from Position. */
	double Farther(double Position, double Low, double High)
	{
		return FMath::Abs(Position - Low) > FMath::Abs(Position - High) ? Low : High;
	}
}

void FVoxelHorizonGpuTiles::Add(FRHICommandListImmediate& RHICmdList, const FVoxelHorizonTileMesh& Mesh)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_Add);
	FScopeLock Lock(&DrawnMutex);
	const uint64 Id = Mesh.Key.Pack();
	const FTile* Previous = Tiles.Find(Id);
	const FVector2f Range = Previous ? FadeRanges[Previous->FadeIndex] : FVector2f(0.f, 1.f);
	RemoveTile(Id);
	FTile& Tile = Tiles.Add(Id);
	Tile.Key = Mesh.Key;
	Tile.FadeIndex = AllocateFade(Range);
	Tile.Slots = Mesh.Slots();
	if (Tile.Slots == 0) { return; }
	Tile.Start = Allocate(RHICmdList, Tile.Slots);
	if (Tile.Start == INDEX_NONE)
	{
		// The buffer cannot grow further: the tile stays out rather than overflowing the pieces' slot bits.
		UE_LOG(LogVoxelTerrain, Warning, TEXT("Horizon: no room for tile %d (%d, %d), %s"), Mesh.Key.Level, Mesh.Key.X, Mesh.Key.Z, *DescribeState());
		FreeFadeIndices.Add(Tile.FadeIndex);
		Tiles.Remove(Id);
		return;
	}
	UploadTile(RHICmdList, Mesh, Tile);
	if (Drawn.Contains(Id))
	{
		InvalidateDrawn();
		UploadFades(RHICmdList);
	}
}

void FVoxelHorizonGpuTiles::WriteNode(const FVoxelHorizonTileMesh& Mesh, const FVoxelHorizonNodeMesh& Source,
	FTile& Tile, int64 Header, FVoxelHorizonQuad* QuadsOut, FVoxelHorizonSurface* SurfacesOut)
{
	FNode& Node = Tile.Nodes.AddDefaulted_GetRef();
	Node.Header = Header;
	Node.Low = Source.Low;
	Node.High = Source.High;
	const int64 Side = Mesh.Key.Side();
	const int64 Bottom = int64(Source.Node) * FVoxelHorizonTileKey::Cells << Mesh.Key.Level;
	const bool HasSurface = Mesh.Key.Level == 0 && Source.Surfaces.Num() == Source.Quads.Num();
	QuadsOut[0] = {static_cast<uint32>(Mesh.Key.X * Side), static_cast<uint32>(Mesh.Key.Z * Side)};
	QuadsOut[1] = {static_cast<uint32>(Bottom), uint32(Mesh.Key.Level) | (HasSurface ? 1u << 8 : 0u)};
	QuadsOut[2] = {Tile.FadeIndex, 0};
	FMemory::Memcpy(QuadsOut + VoxelHorizonDraw::HeaderQuads, Source.Quads.GetData(), Source.Quads.Num() * QuadBytes);
	if (HasSurface)
	{
		FMemory::Memcpy(SurfacesOut + VoxelHorizonDraw::HeaderQuads, Source.Surfaces.GetData(), Source.Surfaces.Num() * SurfaceBytes);
	}
	int64 First = Header + VoxelHorizonDraw::HeaderQuads;
	for (int32 Bucket = 0; Bucket < VoxelHorizonDraw::Buckets; ++Bucket)
	{
		Node.First[Bucket] = First;
		Node.Counts[Bucket] = Source.Counts[Bucket];
		First += Source.Counts[Bucket];
	}
}

void FVoxelHorizonGpuTiles::UploadTile(FRHICommandListImmediate& RHICmdList, const FVoxelHorizonTileMesh& Mesh, FTile& Tile)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_UploadTile);
	auto* QuadsOut = static_cast<FVoxelHorizonQuad*>(RHICmdList.LockBuffer(Quads, static_cast<uint32>(Tile.Start * QuadBytes),
		static_cast<uint32>(Tile.Slots * QuadBytes), RLM_WriteOnly));
	auto* SurfacesOut = static_cast<FVoxelHorizonSurface*>(RHICmdList.LockBuffer(Surfaces, static_cast<uint32>(Tile.Start * SurfaceBytes),
		static_cast<uint32>(Tile.Slots * SurfaceBytes), RLM_WriteOnly));
	int64 At = Tile.Start;
	for (const FVoxelHorizonNodeMesh& Source : Mesh.Nodes)
	{
		WriteNode(Mesh, Source, Tile, At, QuadsOut, SurfacesOut);
		const int64 Used = VoxelHorizonDraw::HeaderQuads + Source.Quads.Num();
		QuadsOut += Used;
		SurfacesOut += Used;
		At += Used;
	}
	RHICmdList.UnlockBuffer(Surfaces);
	RHICmdList.UnlockBuffer(Quads);
}

void FVoxelHorizonGpuTiles::Remove(uint64 Id)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_Remove);
	FScopeLock Lock(&DrawnMutex);
	RemoveTile(Id);
}

void FVoxelHorizonGpuTiles::RemoveTile(uint64 Id)
{
	FTile Tile;
	if (!Tiles.RemoveAndCopyValue(Id, Tile)) { return; }
	if (Drawn.Contains(Id)) { InvalidateDrawn(); }
	FreeFadeIndices.Add(Tile.FadeIndex);
	if (Tile.Slots > 0) { Release(Tile.Start, Tile.Slots); }
}

uint32 FVoxelHorizonGpuTiles::AllocateFade(const FVector2f& Range)
{
	if (FreeFadeIndices.IsEmpty()) { return static_cast<uint32>(FadeRanges.Add(Range)); }
	const uint32 Index = FreeFadeIndices.Pop(EAllowShrinking::No);
	FadeRanges[Index] = Range;
	return Index;
}

void FVoxelHorizonGpuTiles::UploadFades(FRHICommandListImmediate& RHICmdList)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_UploadFades);
	if (FadeRanges.IsEmpty()) { return; }
	if (FadeCapacity < FadeRanges.Num())
	{
		FadeCapacity = static_cast<int32>(FMath::RoundUpToPowerOfTwo(FMath::Max(FadeRanges.Num(), 16)));
		const FRHIBufferCreateDesc Desc = FRHIBufferCreateDesc::Create(TEXT("VoxelHorizonFades"), static_cast<uint32>(FadeCapacity * sizeof(FVector2f)), 0,
			EBufferUsageFlags::Dynamic | EBufferUsageFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask).SetInitActionNone();
		Fades = RHICmdList.CreateBuffer(Desc);
		FadesView = TypedView(RHICmdList, Fades, PF_G32R32F);
	}
	const uint32 Bytes = static_cast<uint32>(FadeRanges.Num() * sizeof(FVector2f));
	void* Out = RHICmdList.LockBuffer(Fades, 0, Bytes, RLM_WriteOnly);
	FMemory::Memcpy(Out, FadeRanges.GetData(), Bytes);
	RHICmdList.UnlockBuffer(Fades);
}

void FVoxelHorizonGpuTiles::SetDrawn(FRHICommandListImmediate& RHICmdList, TArray<FVoxelHorizonDrawTile> InTiles)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_SetDrawn);
	FScopeLock Lock(&DrawnMutex);
	TArray<uint64> Ids;
	Ids.Reserve(InTiles.Num());
	for (const FVoxelHorizonDrawTile& Draw : InTiles)
	{
		Ids.Add(Draw.Id);
		if (const FTile* Tile = Tiles.Find(Draw.Id)) { FadeRanges[Tile->FadeIndex] = Draw.Range; }
	}
	Ids.Sort();
	if (Ids != Drawn)
	{
		Drawn = MoveTemp(Ids);
		InvalidateDrawn();
	}
	UploadFades(RHICmdList);
}

void FVoxelHorizonGpuTiles::SetPlanet(const FVector2f& InPlanet, float InPull)
{
	FScopeLock Lock(&DrawnMutex);
	Planet = InPlanet;
	Pull = InPull;
}

void FVoxelHorizonGpuTiles::InvalidateDrawn()
{
	bDrawnChanged = true;
	Visibility.Reset();
}

void FVoxelHorizonGpuTiles::RefreshDrawn() const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_RefreshDrawn);
	bDrawnChanged = false;
	DrawnTiles.Reset();
	DrawnNodes.Reset();
	for (const uint64 Id : Drawn)
	{
		const FTile* Tile = Tiles.Find(Id);
		if (!Tile || Tile->Nodes.IsEmpty()) { continue; }
		const double Side = static_cast<double>(Tile->Key.Side());
		FDrawnTile& Entry = DrawnTiles.AddDefaulted_GetRef();
		Entry.Min = FVector2D(Tile->Key.X * Side, Tile->Key.Z * Side);
		Entry.Max = Entry.Min + FVector2D(Side);
		Entry.Low = Tile->Nodes[0].Low;
		Entry.High = Tile->Nodes[0].High;
		for (const FNode& Node : Tile->Nodes)
		{
			Entry.Low = FMath::Min(Entry.Low, Node.Low);
			Entry.High = FMath::Max(Entry.High, Node.High);
		}
		Entry.FirstNode = DrawnNodes.Num();
		Entry.NodeCount = Tile->Nodes.Num();
		DrawnNodes.Append(Tile->Nodes);
	}
}

void FVoxelHorizonGpuTiles::VisibilityData(TArray<FIntVector4>& Bounds, TArray<FUintVector4>& Pieces) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_VisibilityData);
	for (const FDrawnTile& Tile : DrawnTiles)
	{
		for (const FNode& Node : TArrayView<const FNode>(DrawnNodes.GetData() + Tile.FirstNode, Tile.NodeCount))
		{
			const uint32 Index = static_cast<uint32>(Bounds.Num() / 2);
			Bounds.Add(FIntVector4(static_cast<int32>(Tile.Min.X), static_cast<int32>(Node.Low), static_cast<int32>(Tile.Min.Y), 0));
			Bounds.Add(FIntVector4(static_cast<int32>(Tile.Max.X), static_cast<int32>(Node.High), static_cast<int32>(Tile.Max.Y), 0));
			for (int32 Bucket = 0; Bucket < VoxelHorizonDraw::Buckets; ++Bucket)
			{
				AddCandidates(Pieces, Node.First[Bucket], Node.Counts[Bucket], Node.Header, Index, Bucket);
			}
		}
	}
}

TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> FVoxelHorizonGpuTiles::VisibilitySource(FRHICommandListBase& Commands) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_VisibilitySource);
	FScopeLock Lock(&DrawnMutex);
	if (bDrawnChanged) { RefreshDrawn(); }
	if (!Visibility)
	{
		TArray<FIntVector4> Bounds;
		TArray<FUintVector4> Pieces;
		VisibilityData(Bounds, Pieces);
		Visibility = MakeHorizonVisibilitySource(Commands, MoveTemp(Bounds), MoveTemp(Pieces));
	}
	return Visibility.ToSharedRef();
}

int64 FVoxelHorizonGpuTiles::Allocate(FRHICommandListImmediate& RHICmdList, int64 Slots)
{
	for (int32 Index = 0; Index < Free.Num(); ++Index)
	{
		FRange& Range = Free[Index];
		if (Range.Count < Slots) { continue; }
		const int64 Start = Range.Start;
		Range.Start += Slots;
		Range.Count -= Slots;
		if (Range.Count == 0) { Free.RemoveAt(Index); }
		return Start;
	}
	return Grow(RHICmdList, Slots) ? Allocate(RHICmdList, Slots) : INDEX_NONE;
}

void FVoxelHorizonGpuTiles::Release(int64 Start, int64 Slots)
{
	int32 Index = Algo::LowerBoundBy(Free, Start, &FRange::Start);
	Free.Insert({Start, Slots}, Index);
	if (Index + 1 < Free.Num() && Free[Index].Start + Free[Index].Count == Free[Index + 1].Start)
	{
		Free[Index].Count += Free[Index + 1].Count;
		Free.RemoveAt(Index + 1);
	}
	if (Index > 0 && Free[Index - 1].Start + Free[Index - 1].Count == Free[Index].Start)
	{
		Free[Index - 1].Count += Free[Index].Count;
		Free.RemoveAt(Index);
	}
}

bool FVoxelHorizonGpuTiles::Grow(FRHICommandListImmediate& RHICmdList, int64 Needed)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_Grow);
	int64 Bigger = FMath::Max(Capacity, FirstCapacity);
	while (Bigger < Capacity + Needed) { Bigger *= 2; }
	// Pieces name their slots in 26 bits.
	if (Bigger > VoxelHorizonDraw::MaxSlots) { return false; }
	Quads = GrowBuffer(RHICmdList, TEXT("VoxelHorizonQuads"), Quads, Capacity, Bigger, QuadBytes);
	Surfaces = GrowBuffer(RHICmdList, TEXT("VoxelHorizonSurfaces"), Surfaces, Capacity, Bigger, SurfaceBytes);
	QuadsView = TypedView(RHICmdList, Quads, PF_R32G32_UINT);
	SurfacesView = TypedView(RHICmdList, Surfaces, PF_R32G32B32A32_UINT);
	Release(Capacity, Bigger - Capacity);
	Capacity = Bigger;
	return true;
}

FString FVoxelHorizonGpuTiles::Describe() const
{
	FScopeLock Lock(&DrawnMutex);
	return DescribeState();
}

FString FVoxelHorizonGpuTiles::DescribeState() const
{
	int64 Free64 = 0;
	for (const FRange& Range : Free) { Free64 += Range.Count; }
	return FString::Printf(TEXT("%d tiles uploaded, %d drawn, %lld of %lld slots used (%.1f MiB at 24 bytes/slot)"),
		Tiles.Num(), Drawn.Num(), Capacity - Free64, Capacity, (Capacity - Free64) * SlotBytes / 1048576.0);
}

double FVoxelHorizonGpuTiles::Drop(double Distance) const
{
	if (Planet.X <= 0) { return 0; }
	const double Beyond = FMath::Max(Distance - Planet.Y, 0.0);
	return Beyond * Beyond / (2.0 * Planet.X);
}

void FVoxelHorizonGpuTiles::Collect(const FSceneView& View, FVoxelHorizonPieces& Out, bool bAllFaces) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonGpuTiles_Collect);
	FScopeLock Lock(&DrawnMutex);
	Out.Solid.Reset();
	Out.Water.Reset();
	if (bDrawnChanged) { RefreshDrawn(); }
	const FVector Origin = View.ViewMatrices.GetViewOrigin();
	// In blocks on the bridge's axes: x east, y up, z south.
	const FVector Camera(Origin.X / 100.0, Origin.Z / 100.0, Origin.Y / 100.0);
	const FConvexVolume& Frustum = View.GetCullingFrustum();
	for (const FDrawnTile& Tile : DrawnTiles) { CollectTile(Out, Tile, Camera, Frustum, bAllFaces); }
}

void FVoxelHorizonGpuTiles::CollectTile(FVoxelHorizonPieces& Out, const FDrawnTile& Tile, const FVector& Camera, const FConvexVolume& Frustum, bool bAllFaces) const
{
	const FVector2D& Min = Tile.Min;
	const FVector2D& Max = Tile.Max;
	const FVector2D Near(FMath::Clamp(Camera.X, Min.X, Max.X), FMath::Clamp(Camera.Z, Min.Y, Max.Y));
	const FVector2D Far(Farther(Camera.X, Min.X, Max.X), Farther(Camera.Z, Min.Y, Max.Y));
	// The shader bends far terrain down with distance, so the boxes reach down by the farthest corner's drop.
	const double NearDrop = Drop(FVector2D::Distance(Near, FVector2D(Camera.X, Camera.Z)));
	const double FarDrop = Drop(FVector2D::Distance(Far, FVector2D(Camera.X, Camera.Z)));
	if (!Visible(Frustum, Min, Max, Tile.Low - FarDrop, Tile.High - NearDrop)) { return; }
	for (const FNode& Node : TArrayView<const FNode>(DrawnNodes.GetData() + Tile.FirstNode, Tile.NodeCount))
	{
		const double Low = Node.Low - FarDrop, High = Node.High - NearDrop;
		if (Tile.NodeCount > 1 && !Visible(Frustum, Min, Max, Low, High)) { continue; }
		// A direction group shows only when some of its faces can face the camera.
		const bool Faces[VoxelHorizonDraw::WaterBucket] = {Camera.X > Min.X, Camera.X < Max.X, Camera.Y > Low,
			Camera.Y < High, Camera.Z > Min.Y, Camera.Z < Max.Y};
		AddNode(Out, Node, Faces, bAllFaces);
	}
}

void FVoxelHorizonGpuTiles::AddNode(FVoxelHorizonPieces& Out, const FNode& Node, const bool (&Faces)[VoxelHorizonDraw::WaterBucket], bool bAllFaces)
{
	for (int32 Bucket = 0; Bucket < VoxelHorizonDraw::WaterBucket; ++Bucket)
	{
		// Canonical fluid tops can slope, so their nominal +Y axis cannot reject the whole group.
		if (Bucket == 2 || Faces[Bucket] || bAllFaces) { AddPieces(Out.Solid, Node.First[Bucket], Node.Counts[Bucket], Node.Header); }
	}
	const int32 Water = VoxelHorizonDraw::WaterBucket;
	AddPieces(Out.Water, Node.First[Water], Node.Counts[Water], Node.Header);
}
