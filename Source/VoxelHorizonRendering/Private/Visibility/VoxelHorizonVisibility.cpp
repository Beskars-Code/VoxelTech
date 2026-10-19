#include "Visibility/VoxelHorizonVisibility.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Engine.h"
#include "GlobalShader.h"
#include "Misc/ScopeLock.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "SceneView.h"
#include "ShaderParameterStruct.h"
#include "VoxelHorizonQuad.h"

namespace
{
	constexpr uint32 WaterBucket = VoxelHorizonDraw::WaterBucket;
	constexpr uint32 CullGroupSize = 64;
	constexpr uint64 PoolKeepFrames = 4;

	class FHorizonInitArgumentsCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FHorizonInitArgumentsCS);
		SHADER_USE_PARAMETER_STRUCT(FHorizonInitArgumentsCS, FGlobalShader);

	public:
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, IndexCount)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, Arguments)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	class FHorizonCullPiecesCS final : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FHorizonCullPiecesCS);
		SHADER_USE_PARAMETER_STRUCT(FHorizonCullPiecesCS, FGlobalShader);

	public:
		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<int4>, NodeBounds)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, Candidates)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, FrustumPlanes)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, SolidPieces)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, WaterPieces)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, Arguments)
			SHADER_PARAMETER(FIntVector4, CameraBlock)
			SHADER_PARAMETER(FVector4f, CameraFraction)
			SHADER_PARAMETER(FVector4f, Planet)
			SHADER_PARAMETER(uint32, PlaneCount)
			SHADER_PARAMETER(uint32, CandidateCount)
			SHADER_PARAMETER(uint32, AllFaces)
		END_SHADER_PARAMETER_STRUCT()

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	IMPLEMENT_GLOBAL_SHADER(FHorizonInitArgumentsCS, "/VoxelHorizon/Private/VoxelHorizonCull.usf", "InitArgumentsCS", SF_Compute);
	IMPLEMENT_GLOBAL_SHADER(FHorizonCullPiecesCS, "/VoxelHorizon/Private/VoxelHorizonCull.usf", "CullPiecesCS", SF_Compute);

	TRefCountPtr<FRDGPooledBuffer> AllocateStorage(FRHICommandListBase& Commands, const FRDGBufferDesc& Desc, const TCHAR* Name)
	{
		const auto Native = FRHIBufferCreateDesc::Create(Name, Desc.GetSize(), Desc.BytesPerElement, Desc.Usage)
			.SetInitialState(RHIGetDefaultResourceState(Desc.Usage, false));
		FBufferRHIRef Buffer = Commands.CreateBuffer(Native);
		return new FRDGPooledBuffer(Commands, MoveTemp(Buffer), Desc, Desc.NumElements, Name);
	}

	template <typename T>
	TRefCountPtr<FRDGPooledBuffer> UploadMetadata(FRHICommandListBase& Commands, TArray<T> Data, const TCHAR* Name)
	{
		if (Data.IsEmpty()) { Data.AddZeroed(); }
		auto Buffer = AllocateStorage(Commands, FRDGBufferDesc::CreateStructuredDesc(sizeof(T), Data.Num()), Name);
		const uint32 Bytes = static_cast<uint32>(Data.Num() * sizeof(T));
		void* Target = Commands.LockBuffer(Buffer->GetRHI(), 0, Bytes, RLM_WriteOnly);
		FMemory::Memcpy(Target, Data.GetData(), Bytes);
		Commands.UnlockBuffer(Buffer->GetRHI());
		return Buffer;
	}

	TRefCountPtr<FRDGPooledBuffer> PieceBuffer(FRHICommandListBase& Commands, uint32 Capacity, const TCHAR* Name)
	{
		return AllocateStorage(Commands, FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), FMath::Max(Capacity, 1u) * 2u), Name);
	}

	struct FViewInputs
	{
		TArray<FVector4f> Planes;
		FIntVector4 CameraBlock;
		FVector4f CameraFraction;
		FVector4f Planet;
		uint32 PlaneCount;
		ERHIFeatureLevel::Type FeatureLevel;
		bool bAllFaces;
	};

	FViewInputs ViewInputs(const FSceneView& View, FVector2f Planet, float Pull, bool bAllFaces)
	{
		const FVector Origin = View.ViewMatrices.GetViewOrigin();
		const FVector Blocks(Origin.X / 100.0, Origin.Z / 100.0, Origin.Y / 100.0);
		const FIntVector Block(FMath::FloorToInt32(Blocks.X), FMath::FloorToInt32(Blocks.Y), FMath::FloorToInt32(Blocks.Z));
		TArray<FVector4f> Planes;
		for (const FPlane& Plane : View.GetCullingFrustum().Planes)
		{
			const double Distance = (Plane.W - FVector::DotProduct(FVector(Plane), Origin)) / 100.0;
			Planes.Add(FVector4f(static_cast<float>(Plane.X), static_cast<float>(Plane.Z), static_cast<float>(Plane.Y), static_cast<float>(Distance)));
		}
		const uint32 Count = static_cast<uint32>(Planes.Num());
		return {MoveTemp(Planes),
			FIntVector4(Block.X, Block.Y, Block.Z, 0), FVector4f(FVector3f(Blocks - FVector(Block)), 0),
			FVector4f(Planet.X, Planet.Y, Pull, 0), Count, View.GetFeatureLevel(), bAllFaces};
	}

	bool ShadersAvailable(ERHIFeatureLevel::Type FeatureLevel)
	{
		if (FeatureLevel < ERHIFeatureLevel::SM5) { return false; }
		const FGlobalShaderMap* Map = GetGlobalShaderMap(FeatureLevel);
		const TOptionalShaderMapRef<FHorizonInitArgumentsCS> Init(Map);
		const TOptionalShaderMapRef<FHorizonCullPiecesCS> Cull(Map);
		return Init.IsValid() && Cull.IsValid();
	}

	struct FQueuedView
	{
		TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> Source;
		TSharedRef<FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> Output;
		FViewInputs View;
	};

	struct FPoolEntry
	{
		TSharedRef<FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> Output;
		uint64 LastFrame;
	};

	struct FGraphOutputs
	{
		FRDGBufferRef Solid;
		FRDGBufferRef Water;
		FRDGBufferRef Arguments;
	};

	void InitArguments(FRDGBuilder& Graph, FRDGBufferRef Arguments, ERHIFeatureLevel::Type FeatureLevel)
	{
		auto* Parameters = Graph.AllocParameters<FHorizonInitArgumentsCS::FParameters>();
		Parameters->IndexCount = VoxelHorizonDraw::PieceQuads * 6;
		Parameters->Arguments = Graph.CreateUAV(FRDGBufferUAVDesc(Arguments, PF_R32_UINT));
		TShaderMapRef<FHorizonInitArgumentsCS> Shader(GetGlobalShaderMap(FeatureLevel));
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("Horizon.InitArguments"), ERDGPassFlags::Compute, Shader, Parameters, FIntVector(1, 1, 1));
	}

	void ExposeOutputs(FRDGBuilder& Graph, const FGraphOutputs& Outputs)
	{
		Graph.UseExternalAccessMode(Outputs.Solid, ERHIAccess::SRVMask);
		Graph.UseExternalAccessMode(Outputs.Water, ERHIAccess::SRVMask);
		Graph.UseExternalAccessMode(Outputs.Arguments, ERHIAccess::IndirectArgs);
	}
}

FVoxelHorizonVisibilitySource::FVoxelHorizonVisibilitySource(FRHICommandListBase& Commands,
	TArray<FIntVector4> Bounds, TArray<FUintVector4> Pieces)
	: PiecesCount(static_cast<uint32>(Pieces.Num()))
{
	check(Bounds.Num() % 2 == 0);
	for (const FUintVector4& Piece : Pieces)
	{
		check(Piece.Z < static_cast<uint32>(Bounds.Num() / 2));
		check(Piece.W <= WaterBucket);
		if (Piece.W == WaterBucket) { ++WaterCount; }
		else { ++SolidCount; }
	}
	NodeBounds = UploadMetadata(Commands, MoveTemp(Bounds), TEXT("HorizonVisibilityBounds"));
	Candidates = UploadMetadata(Commands, MoveTemp(Pieces), TEXT("HorizonVisibilityCandidates"));
}

FVoxelHorizonVisibilitySource::~FVoxelHorizonVisibilitySource() = default;

FVoxelHorizonVisibilityDraw::FVoxelHorizonVisibilityDraw(FRHICommandListBase& Commands, uint32 SolidCapacity, uint32 WaterCapacity)
	: SolidCount(SolidCapacity), WaterCount(WaterCapacity)
{
	SolidStorage = PieceBuffer(Commands, SolidCapacity, TEXT("HorizonVisibleSolid"));
	WaterStorage = PieceBuffer(Commands, WaterCapacity, TEXT("HorizonVisibleWater"));
	ArgumentStorage = AllocateStorage(Commands, FRDGBufferDesc::CreateIndirectDesc<FRHIDrawIndexedIndirectParameters>(2), TEXT("HorizonDrawArguments"));
	SolidPieces = SolidStorage->GetSRV(Commands, FRHIBufferSRVCreateInfo(PF_R32_UINT));
	WaterPieces = WaterStorage->GetSRV(Commands, FRHIBufferSRVCreateInfo(PF_R32_UINT));
	Arguments = ArgumentStorage->GetRHI();
}

FVoxelHorizonVisibilityDraw::~FVoxelHorizonVisibilityDraw() = default;

class FVoxelHorizonVisibilityRenderer
{
public:
	void Register(UEngine& Engine)
	{
		if (PreHandle.IsValid()) { return; }
		BoundEngine = &Engine;
		PreHandle = Engine.GetPreRenderDelegateEx().AddRaw(this, &FVoxelHorizonVisibilityRenderer::PreRender);
		PostHandle = Engine.GetPostRenderDelegateEx().AddRaw(this, &FVoxelHorizonVisibilityRenderer::PostRender);
	}

	void Unregister()
	{
		if (UEngine* Engine = BoundEngine.Get())
		{
			Engine->GetPreRenderDelegateEx().Remove(PreHandle);
			Engine->GetPostRenderDelegateEx().Remove(PostHandle);
		}
		PreHandle.Reset();
		PostHandle.Reset();
		BoundEngine.Reset();
	}

	TSharedPtr<const FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> Queue(FRHICommandListBase& Commands,
		TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> Source, const FSceneView& View,
		FVector2f Planet, float Pull, bool bAllFaces)
	{
		FScopeLock Lock(&Mutex);
		if (!PreHandle.IsValid() || bInFrame) { return nullptr; }
		auto Output = Acquire(Commands, *Source);
		Work.Add({Source, Output, ViewInputs(View, Planet, Pull, bAllFaces)});
		return Output;
	}

	void ReleaseBuffers()
	{
		FScopeLock Lock(&Mutex);
		Work.Reset();
		Pool.Reset();
		bInFrame = false;
	}

private:
	bool Fits(const FPoolEntry& Entry, const FVoxelHorizonVisibilitySource& Source) const
	{
		return Entry.LastFrame < Frame && Entry.Output->SolidCount >= Source.SolidCount && Entry.Output->WaterCount >= Source.WaterCount;
	}

	TSharedRef<FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> Acquire(FRHICommandListBase& Commands, const FVoxelHorizonVisibilitySource& Source)
	{
		for (FPoolEntry& Entry : Pool)
		{
			if (!Fits(Entry, Source)) { continue; }
			Entry.LastFrame = Frame;
			return Entry.Output;
		}
		TSharedRef<FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> Output = MakeShareable(new FVoxelHorizonVisibilityDraw(Commands, Source.SolidCount, Source.WaterCount));
		Pool.Add({Output, Frame});
		return Output;
	}

	void PreRender(FRDGBuilder& Graph)
	{
		FScopeLock Lock(&Mutex);
		bInFrame = true;
		for (const FQueuedView& Item : Work) { Submit(Graph, Item); }
	}

	void PostRender(FRDGBuilder& Graph)
	{
		FScopeLock Lock(&Mutex);
		Work.Reset();
		bInFrame = false;
		++Frame;
		Pool.RemoveAll([this](const FPoolEntry& Entry) { return Frame - Entry.LastFrame > PoolKeepFrames; });
	}

	void Submit(FRDGBuilder& Graph, const FQueuedView& Item)
	{
		const FGraphOutputs Outputs{Graph.RegisterExternalBuffer(Item.Output->SolidStorage),
			Graph.RegisterExternalBuffer(Item.Output->WaterStorage), Graph.RegisterExternalBuffer(Item.Output->ArgumentStorage)};
		InitArguments(Graph, Outputs.Arguments, Item.View.FeatureLevel);
		if (Item.Source->PiecesCount > 0) { Cull(Graph, Item, Outputs); }
		ExposeOutputs(Graph, Outputs);
	}

	void Cull(FRDGBuilder& Graph, const FQueuedView& Item, const FGraphOutputs& Outputs)
	{
		auto* Parameters = Graph.AllocParameters<FHorizonCullPiecesCS::FParameters>();
		Parameters->NodeBounds = Graph.CreateSRV(Graph.RegisterExternalBuffer(Item.Source->NodeBounds));
		Parameters->Candidates = Graph.CreateSRV(Graph.RegisterExternalBuffer(Item.Source->Candidates));
		Parameters->FrustumPlanes = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("HorizonVisibilityPlanes"), TConstArrayView<FVector4f>(Item.View.Planes)));
		Parameters->SolidPieces = Graph.CreateUAV(FRDGBufferUAVDesc(Outputs.Solid, PF_R32_UINT));
		Parameters->WaterPieces = Graph.CreateUAV(FRDGBufferUAVDesc(Outputs.Water, PF_R32_UINT));
		Parameters->Arguments = Graph.CreateUAV(FRDGBufferUAVDesc(Outputs.Arguments, PF_R32_UINT));
		Parameters->CameraBlock = Item.View.CameraBlock;
		Parameters->CameraFraction = Item.View.CameraFraction;
		Parameters->Planet = Item.View.Planet;
		Parameters->PlaneCount = Item.View.PlaneCount;
		Parameters->CandidateCount = Item.Source->PiecesCount;
		Parameters->AllFaces = Item.View.bAllFaces;
		TShaderMapRef<FHorizonCullPiecesCS> Shader(GetGlobalShaderMap(Item.View.FeatureLevel));
		const FIntVector Groups(FMath::DivideAndRoundUp(Item.Source->PiecesCount, CullGroupSize), 1, 1);
		FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("Horizon.CullPieces"), ERDGPassFlags::Compute, Shader, Parameters, Groups);
	}

	FCriticalSection Mutex;
	TWeakObjectPtr<UEngine> BoundEngine;
	FDelegateHandle PreHandle;
	FDelegateHandle PostHandle;
	TArray<FQueuedView> Work;
	TArray<FPoolEntry> Pool;
	uint64 Frame = 1;
	bool bInFrame = false;
};

namespace
{
	FVoxelHorizonVisibilityRenderer& Renderer()
	{
		static FVoxelHorizonVisibilityRenderer Instance;
		return Instance;
	}
}

TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> MakeHorizonVisibilitySource(
	FRHICommandListBase& Commands, TArray<FIntVector4> Bounds, TArray<FUintVector4> Pieces)
{
	TSharedRef<FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> Source =
		MakeShareable(new FVoxelHorizonVisibilitySource(Commands, MoveTemp(Bounds), MoveTemp(Pieces)));
	return Source;
}

TSharedPtr<const FVoxelHorizonVisibilityDraw, ESPMode::ThreadSafe> QueueHorizonVisibility(
	FRHICommandListBase& Commands, TSharedRef<const FVoxelHorizonVisibilitySource, ESPMode::ThreadSafe> Source,
	const FSceneView& View, FVector2f Planet, float Pull, bool bAllFaces)
{
	if (!ShadersAvailable(View.GetFeatureLevel())) { return nullptr; }
	// SM5 limits a one-dimensional dispatch to 65,535 groups. Larger snapshots keep the CPU path.
	if (Source->CandidateCount() > 65535u * CullGroupSize) { return nullptr; }
	return Renderer().Queue(Commands, MoveTemp(Source), View, Planet, Pull, bAllFaces);
}

void InitializeHorizonVisibility()
{
	if (GEngine) { Renderer().Register(*GEngine); }
}

void ReleaseHorizonVisibility()
{
	ENQUEUE_RENDER_COMMAND(ReleaseHorizonVisibility)([](FRHICommandListImmediate&)
	{
		Renderer().Unregister();
		Renderer().ReleaseBuffers();
	});
	FlushRenderingCommands();
}
