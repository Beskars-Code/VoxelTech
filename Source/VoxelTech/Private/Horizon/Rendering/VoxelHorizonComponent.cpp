#include "Horizon/Rendering/VoxelHorizonComponent.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Horizon/Rendering/VoxelHorizonGpuTiles.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshElementCollector.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "VoxelHorizonQuadVertexFactory.h"
#include "Visibility/VoxelHorizonVisibility.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);

namespace
{
	TAutoConsoleVariable<int32> Debug(TEXT("voxel.Horizon.Debug"), 0,
		TEXT("Far terrain draw checks, added together: 1 reverses face culling, 2 draws every direction group, 16 draws with Unreal's default material (no seam mask, fade or textures), 32 colors far land (not water) by detail level, each its own hue."));
	TAutoConsoleVariable<int32> LogDraws(TEXT("voxel.Horizon.LogDraws"), 0,
		TEXT("Log what far terrain draws, once a second: pieces per view, the render thread time listing and submitting them, and the tiles uploaded and drawn."));
	TAutoConsoleVariable<int32> GpuCulling(TEXT("voxel.Horizon.GpuCulling"), 1,
		TEXT("Build visible far-terrain draw lists on the GPU. Zero uses the CPU fallback."));

	/** One draw's inputs, kept by the collector until the frame is drawn. */
	struct FHorizonDraw final : FOneFrameResource
	{
		FVoxelHorizonDrawData Data;
		TSharedPtr<const FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> Visibility;
	};

	class FVoxelHorizonSceneProxy final : public FPrimitiveSceneProxy
	{
	public:
		FVoxelHorizonSceneProxy(UVoxelHorizonComponent* Component, TSharedRef<FVoxelHorizonGpuTiles, ESPMode::ThreadSafe> InGpu)
			: FPrimitiveSceneProxy(Component), Gpu(MoveTemp(InGpu)), Factory(GetScene().GetFeatureLevel()),
			  Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform()))
		{
			for (int32 Index = 0; Index < 2; ++Index)
			{
				UMaterialInterface* Material = Component->GetMaterial(Index);
				Materials[Index] = (Material ? Material : UMaterial::GetDefaultMaterial(MD_Surface))->GetRenderProxy();
			}
		}

		SIZE_T GetTypeHash() const override
		{
			static size_t Unique;
			return reinterpret_cast<SIZE_T>(&Unique);
		}

		void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override { Factory.InitResource(RHICmdList); }
		void DestroyRenderThreadResources() override { Factory.ReleaseResource(); }

		void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily,
			uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			if (!Gpu->GetQuads() || !Gpu->GetSurfaces() || !Gpu->GetFades()) { return; }
			for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
			{
				if (!(VisibilityMap & (1u << ViewIndex))) { continue; }
				DrawView(Collector, ViewIndex, *Views[ViewIndex]);
			}
		}

		FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bDynamicRelevance = true;
			Result.bRenderInMainPass = ShouldRenderInMainPass();
			Result.bRenderInDepthPass = ShouldRenderInDepthPass();
			Result.bShadowRelevance = IsShadowCast(View);
			Relevance.SetPrimitiveViewRelevance(Result);
			// Far terrain never moves: camera motion comes from depth.
			Result.bVelocityRelevance = false;
			return Result;
		}

		bool CanBeOccluded() const override { return false; }
		uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

	private:
		/** Lists one view's pieces and adds the solid and water draws, logging what it did once a second when asked. */
		void DrawView(FMeshElementCollector& Collector, int32 ViewIndex, const FSceneView& View) const
		{
			const uint64 Start = FPlatformTime::Cycles64();
			const FVoxelHorizonVertexParameters Parameters = DrawParameters(View);
			const bool bPlain = (Debug.GetValueOnRenderThread() & 16) != 0;
			const FMaterialRenderProxy* Plain = UMaterial::GetDefaultMaterial(MD_Surface)->GetRenderProxy();
			if (DrawGpu(Collector, ViewIndex, View, Parameters, bPlain ? Plain : Materials[0], bPlain ? Plain : Materials[1])) { return; }
			Gpu->Collect(View, Pieces, (Debug.GetValueOnRenderThread() & 2) != 0);
			AddDraw(Collector, ViewIndex, Pieces.Solid, bPlain ? Plain : Materials[0], Parameters);
			AddDraw(Collector, ViewIndex, Pieces.Water, bPlain ? Plain : Materials[1], Parameters);
			if (LogDraws.GetValueOnRenderThread() && FPlatformTime::Seconds() >= NextLog)
			{
				NextLog = FPlatformTime::Seconds() + 1.0;
				UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon draw: view %d, %d solid and %d water pieces in %.3f ms, %s, camera block (%d, %d, %d)"),
					ViewIndex, Pieces.Solid.Num() / 2, Pieces.Water.Num() / 2, FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Start),
					*Gpu->Describe(), Parameters.CameraBlock.X, Parameters.CameraBlock.Y, Parameters.CameraBlock.Z);
			}
		}

		bool DrawGpu(FMeshElementCollector& Collector, int32 ViewIndex, const FSceneView& View,
			const FVoxelHorizonVertexParameters& Parameters, const FMaterialRenderProxy* Solid, const FMaterialRenderProxy* Water) const
		{
			if (!GpuCulling.GetValueOnRenderThread()) { return false; }
			const uint64 Start = FPlatformTime::Cycles64();
			const auto Source = Gpu->VisibilitySource(Collector.GetRHICommandList());
			const auto Draw = QueueHorizonVisibility(Collector.GetRHICommandList(), Source, View, Gpu->GetPlanet(), Gpu->GetPull(),
				(Debug.GetValueOnRenderThread() & 2) != 0);
			if (!Draw) { return false; }
			AddIndirectDraw(Collector, ViewIndex, Draw, false, Solid, Parameters);
			AddIndirectDraw(Collector, ViewIndex, Draw, true, Water, Parameters);
			LogGpuDraw(ViewIndex, *Source, Start);
			return true;
		}

		void LogGpuDraw(int32 ViewIndex, const FVoxelHorizonVisibilitySource& Source, uint64 Start) const
		{
			if (!LogDraws.GetValueOnRenderThread() || FPlatformTime::Seconds() < NextLog) { return; }
			NextLog = FPlatformTime::Seconds() + 1.0;
			UE_LOG(LogVoxelTerrain, Log, TEXT("Horizon GPU draw: view %d, %u solid and %u water candidate pieces, CPU submission %.3f ms, %s"),
				ViewIndex, Source.SolidCapacity(), Source.WaterCapacity(), FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Start), *Gpu->Describe());
		}

		FVoxelHorizonVertexParameters DrawParameters(const FSceneView& View) const
		{
			const FVector Origin = View.ViewMatrices.GetViewOrigin();
			// The bridge's axes: x east (Unreal X), y up (Unreal Z), z south (Unreal Y); blocks are meters.
			const FVector Blocks(Origin.X / 100.0, Origin.Z / 100.0, Origin.Y / 100.0);
			const FIntVector Block(FMath::FloorToInt32(Blocks.X), FMath::FloorToInt32(Blocks.Y), FMath::FloorToInt32(Blocks.Z));
			const FVector Corner(Block.X * 100.0, Block.Z * 100.0, Block.Y * 100.0);
			FVoxelHorizonVertexParameters Parameters;
			Parameters.Quads = Gpu->GetQuads();
			Parameters.Surfaces = Gpu->GetSurfaces();
			Parameters.Fades = Gpu->GetFades();
			Parameters.CameraBlock = FIntVector4(Block.X, Block.Y, Block.Z, 0);
			Parameters.CameraFraction = FVector4f(FVector3f(Blocks - FVector(Block)), Gpu->GetPull());
			Parameters.TranslatedBlockOrigin = FVector4f(FVector3f(Corner + View.ViewMatrices.GetPreViewTranslation()), 0.f);
			const float ColorLevels = (Debug.GetValueOnRenderThread() & 32) ? 1.f : 0.f;
			Parameters.Planet = FVector4f(Gpu->GetPlanet().X, Gpu->GetPlanet().Y, ColorLevels, 0.f);
			return Parameters;
		}

		void AddDraw(FMeshElementCollector& Collector, int32 ViewIndex, const TArray<uint32>& Words,
			const FMaterialRenderProxy* Material, const FVoxelHorizonVertexParameters& Parameters) const
		{
			if (Words.IsEmpty()) { return; }
			FGlobalDynamicReadBuffer::FAllocation Allocation = Collector.GetDynamicReadBuffer().AllocateUInt32(Words.Num());
			FMemory::Memcpy(Allocation.Buffer, Words.GetData(), Words.Num() * sizeof(uint32));
			FVoxelHorizonVertexParameters DrawInputs = Parameters;
			DrawInputs.Pieces = Allocation.SRV;
			FHorizonDraw& Draw = Collector.AllocateOneFrameResource<FHorizonDraw>();
			Draw.Data.Parameters = TUniformBufferRef<FVoxelHorizonVertexParameters>::CreateUniformBufferImmediate(DrawInputs, UniformBuffer_SingleFrame);
			FMeshBatch& Mesh = MakeMesh(Collector, Material, Draw);
			Mesh.Elements[0].NumPrimitives = FVoxelHorizonQuadVertexFactory::TrianglesPerPiece;
			Mesh.Elements[0].NumInstances = static_cast<uint32>(Words.Num() / 2);
			Collector.AddMesh(ViewIndex, Mesh);
		}

		void AddIndirectDraw(FMeshElementCollector& Collector, int32 ViewIndex,
			TSharedPtr<const FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> Visibility, bool bWater,
			const FMaterialRenderProxy* Material, const FVoxelHorizonVertexParameters& Parameters) const
		{
			FVoxelHorizonVertexParameters Inputs = Parameters;
			Inputs.Pieces = bWater ? Visibility->WaterPieces : Visibility->SolidPieces;
			FHorizonDraw& Draw = Collector.AllocateOneFrameResource<FHorizonDraw>();
			Draw.Visibility = MoveTemp(Visibility);
			Draw.Data.Parameters = TUniformBufferRef<FVoxelHorizonVertexParameters>::CreateUniformBufferImmediate(Inputs, UniformBuffer_SingleFrame);
			FMeshBatch& Mesh = MakeMesh(Collector, Material, Draw);
			FMeshBatchElement& Element = Mesh.Elements[0];
			Element.NumPrimitives = 0;
			Element.IndirectArgsBuffer = Draw.Visibility->Arguments;
			Element.IndirectArgsOffset = bWater ? sizeof(FRHIDrawIndexedIndirectParameters) : 0;
			Collector.AddMesh(ViewIndex, Mesh);
		}

		FMeshBatch& MakeMesh(FMeshElementCollector& Collector, const FMaterialRenderProxy* Material, FHorizonDraw& Draw) const
		{
			FMeshBatch& Mesh = Collector.AllocateMesh();
			Mesh.VertexFactory = &Factory;
			Mesh.MaterialRenderProxy = Material;
			Mesh.Type = PT_TriangleList;
			Mesh.DepthPriorityGroup = SDPG_World;
			Mesh.bCanApplyViewModeOverrides = false;
			Mesh.CastShadow = false;
			Mesh.ReverseCulling = (Debug.GetValueOnRenderThread() & 1) != 0;
			FMeshBatchElement& Element = Mesh.Elements[0];
			Element.IndexBuffer = &FVoxelHorizonQuadVertexFactory::GetIndexBuffer();
			Element.FirstIndex = 0;
			Element.NumInstances = 1;
			Element.MinVertexIndex = 0;
			Element.MaxVertexIndex = FVoxelHorizonQuadVertexFactory::VerticesPerPiece - 1;
			Element.PrimitiveUniformBuffer = GetUniformBuffer();
			Element.UserData = &Draw.Data;
			return Mesh;
		}

		TSharedRef<FVoxelHorizonGpuTiles, ESPMode::ThreadSafe> Gpu;
		FVoxelHorizonQuadVertexFactory Factory;
		FMaterialRelevance Relevance;
		const FMaterialRenderProxy* Materials[2] = {};
		mutable double NextLog = 0;
		/** Kept between frames so its lists keep their memory. */
		mutable FVoxelHorizonPieces Pieces;
	};
}

UVoxelHorizonComponent::UVoxelHorizonComponent()
	: Gpu(MakeShared<FVoxelHorizonGpuTiles, ESPMode::ThreadSafe>())
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCanEverAffectNavigation(false);
	SetCastShadow(false);
	bVisibleInRayTracing = false;
	bAffectDynamicIndirectLighting = false;
	bAffectDistanceFieldLighting = false;
	bNeverDistanceCull = true;
}

void UVoxelHorizonComponent::AddTile(FVoxelHorizonTileMeshRef Mesh)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonComponent_AddTile);
	if (!Gpu) { return; }
	ENQUEUE_RENDER_COMMAND(VoxelHorizonAddTile)([Tiles = Gpu, Mesh](FRHICommandListImmediate& RHICmdList)
	{
		Tiles->Add(RHICmdList, *Mesh);
	});
}

void UVoxelHorizonComponent::RemoveTile(const FVoxelHorizonTileKey& Key)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonComponent_RemoveTile);
	if (!Gpu) { return; }
	ENQUEUE_RENDER_COMMAND(VoxelHorizonRemoveTile)([Tiles = Gpu, Id = Key.Pack()](FRHICommandListImmediate&)
	{
		Tiles->Remove(Id);
	});
}

void UVoxelHorizonComponent::SetDrawn(TArray<FVoxelHorizonDrawTile> Drawn)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonComponent_SetDrawn);
	if (!Gpu) { return; }
	ENQUEUE_RENDER_COMMAND(VoxelHorizonSetDrawn)([Tiles = Gpu, Drawn = MoveTemp(Drawn)](FRHICommandListImmediate& Commands) mutable
	{
		Tiles->SetDrawn(Commands, MoveTemp(Drawn));
	});
}

void UVoxelHorizonComponent::SetPlanet(double Radius, double Flat, double Pull)
{
	if (!Gpu) { return; }
	ENQUEUE_RENDER_COMMAND(VoxelHorizonSetPlanet)([Tiles = Gpu, Planet = FVector2f(Radius, Flat), Share = float(Pull)](FRHICommandListImmediate&)
	{
		Tiles->SetPlanet(Planet, Share);
	});
}

FPrimitiveSceneProxy* UVoxelHorizonComponent::CreateSceneProxy()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonComponent_CreateSceneProxy);
	return Gpu ? new FVoxelHorizonSceneProxy(this, Gpu.ToSharedRef()) : nullptr;
}

FBoxSphereBounds UVoxelHorizonComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonComponent_CalcBounds);
	// The whole world (300 km wide, 645 m tall): which tiles show is the render thread's choice, each frame.
	const double Reach = 2.0e7;
	return FBoxSphereBounds(FBox(FVector(-Reach, -Reach, -1.0e5), FVector(Reach, Reach, 2.0e5)));
}

void UVoxelHorizonComponent::OnUnregister()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VoxelHorizonComponent_OnUnregister);
	Super::OnUnregister();
	if (!GetOwner() || !GetOwner()->IsActorBeingDestroyed()) { return; }
	// The tiles' graphics memory goes on the render thread, after every command still using it.
	ENQUEUE_RENDER_COMMAND(VoxelHorizonRelease)([Tiles = MoveTemp(Gpu)](FRHICommandListImmediate&) mutable { Tiles.Reset(); });
}
