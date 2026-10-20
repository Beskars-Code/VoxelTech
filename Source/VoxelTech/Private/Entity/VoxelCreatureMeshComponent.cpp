#include "Entity/VoxelCreatureMeshComponent.h"

#include "Gameplay/VoxelGameplayCore.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "MeshElementCollector.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RHIResourceUtils.h"
#include "RenderingThread.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "VoxelCreatureVertexFactory.h"

/** A creature's mesh: every part's vertices and triangles in one list, and a box holding it in any pose. */
struct FVoxelCreatureMeshData
{
	TArray<FVoxelCreatureVertex> Vertices;
	TArray<uint32> Indices;
	int32 PartCount = 0;
	FBox Bounds = FBox(ForceInit);
};

namespace
{
	using FMeshRef = TSharedRef<const FVoxelCreatureMeshData, ESPMode::ThreadSafe>;

	/** Floats of one placement: three rows of four (FVoxelCreatureVertexParameters). */
	constexpr int32 PlacementFloats = 12;
	/** A pose moves parts this much beyond the rest pose's box, as a share of its largest side (a rearing horse, a
	 *  stretching cat): bounds that never change spare the engine a bounds update every frame. */
	constexpr double PoseReach = 0.5;

	class FCreatureVertices final : public FVertexBuffer
	{
	public:
		explicit FCreatureVertices(FMeshRef InMesh) : Mesh(MoveTemp(InMesh)) {}

		void InitRHI(FRHICommandListBase& RHICmdList) override
		{
			VertexBufferRHI = UE::RHIResourceUtils::CreateVertexBufferFromArray(RHICmdList, TEXT("VoxelCreatureVertices"),
				EBufferUsageFlags::Static, TConstArrayView<FVoxelCreatureVertex>(Mesh->Vertices));
		}

	private:
		FMeshRef Mesh;
	};

	class FCreatureIndices final : public FIndexBuffer
	{
	public:
		explicit FCreatureIndices(FMeshRef InMesh) : Mesh(MoveTemp(InMesh)) {}

		void InitRHI(FRHICommandListBase& RHICmdList) override
		{
			IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(RHICmdList, TEXT("VoxelCreatureIndices"),
				EBufferUsageFlags::Static, TConstArrayView<uint32>(Mesh->Indices));
		}

	private:
		FMeshRef Mesh;
	};

	/** The rows of one placement (FVoxelCreatureVertexParameters): a point p in the part goes to dot(row, (p, 1)). */
	void AppendRows(TArray<float>& Rows, const FTransform& Placement)
	{
		const FMatrix Matrix = Placement.ToMatrixWithScale();
		for (int32 Row = 0; Row < 3; ++Row)
		{
			Rows.Append({float(Matrix.M[0][Row]), float(Matrix.M[1][Row]), float(Matrix.M[2][Row]), float(Matrix.M[3][Row])});
		}
	}

	/**
	 * Draws one creature: its mesh and one buffer of its parts' placements, the newest pose and the one before
	 * (motion vectors), rewritten when the game sends a pose. Drawing only reads them, so several views
	 * may gather it at once.
	 */
	class FVoxelCreatureSceneProxy final : public FPrimitiveSceneProxy
	{
	public:
		FVoxelCreatureSceneProxy(UVoxelCreatureMeshComponent* Component, FMeshRef InMesh, TArray<float> InPose)
			: FPrimitiveSceneProxy(Component), Mesh(InMesh), Vertices(InMesh), Indices(InMesh),
			  Factory(GetScene().GetFeatureLevel(), Vertices), Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform())),
			  Pose(MoveTemp(InPose))
		{
			UMaterialInterface* Material = Component->GetMaterial(0);
			MaterialProxy = (Material ? Material : UMaterial::GetDefaultMaterial(MD_Surface))->GetRenderProxy();
			// Its parts move every frame without the primitive moving: it always writes motion vectors.
			bAlwaysHasVelocity = true;
			// Its transforms come from the GPU scene.
			EnableGPUSceneSupportFlags();
		}

		SIZE_T GetTypeHash() const override
		{
			static size_t Unique;
			return reinterpret_cast<SIZE_T>(&Unique);
		}

		void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override
		{
			Vertices.InitResource(RHICmdList);
			Indices.InitResource(RHICmdList);
			Factory.InitResource(RHICmdList);
			const uint32 Bytes = static_cast<uint32>(Mesh->PartCount * PlacementFloats * 2 * sizeof(float));
			const FRHIBufferCreateDesc Desc = FRHIBufferCreateDesc::Create(TEXT("VoxelCreatureParts"), Bytes, 0,
				EBufferUsageFlags::Dynamic | EBufferUsageFlags::ShaderResource).SetInitialState(ERHIAccess::SRVMask).SetInitActionNone();
			Parts = RHICmdList.CreateBuffer(Desc);
			PartsView = RHICmdList.CreateShaderResourceView(Parts,
				FRHIViewDesc::CreateBufferSRV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_R32_FLOAT));
			FVoxelCreatureVertexParameters Parameters;
			Parameters.Parts = PartsView;
			Parameters.PartCount = static_cast<uint32>(Mesh->PartCount);
			Draw.Parameters = TUniformBufferRef<FVoxelCreatureVertexParameters>::CreateUniformBufferImmediate(Parameters, UniformBuffer_MultiFrame);
			Previous = Pose;
			Upload(RHICmdList);
		}

		void DestroyRenderThreadResources() override
		{
			Draw.Parameters.SafeRelease();
			PartsView.SafeRelease();
			Parts.SafeRelease();
			Factory.ReleaseResource();
			Indices.ReleaseResource();
			Vertices.ReleaseResource();
		}

		/** A new pose: the one drawn so far becomes the previous one. A creature updated less than every frame (far
		 *  away) keeps a little motion between its poses, which only blurs it as much as it moved. */
		void SetPose_RenderThread(FRHICommandListBase& RHICmdList, TArray<float> NewPose)
		{
			Previous = Pose.Num() == NewPose.Num() ? MoveTemp(Pose) : NewPose;
			Pose = MoveTemp(NewPose);
			Upload(RHICmdList);
		}

		void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily,
			uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			if (!bUploaded || Mesh->Indices.IsEmpty())
			{
				return;
			}
			for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
			{
				if (VisibilityMap & (1u << ViewIndex))
				{
					AddDraw(Collector, ViewIndex);
				}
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
			Result.bVelocityRelevance = DrawsVelocity() && Result.bOpaque && Result.bRenderInMainPass;
			return Result;
		}

		uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

	private:
		/** Writes the newest pose and the one before into the parts buffer, part by part, as the shader reads them. */
		void Upload(FRHICommandListBase& RHICmdList)
		{
			const int32 Floats = Mesh->PartCount * PlacementFloats;
			bUploaded = Parts && Pose.Num() == Floats && Previous.Num() == Floats;
			if (!bUploaded)
			{
				return;
			}
			float* Rows = static_cast<float*>(RHICmdList.LockBuffer(Parts, 0, Floats * 2 * sizeof(float), RLM_WriteOnly));
			for (int32 Part = 0; Part < Mesh->PartCount; ++Part)
			{
				FMemory::Memcpy(Rows + Part * PlacementFloats * 2, Pose.GetData() + Part * PlacementFloats, PlacementFloats * sizeof(float));
				FMemory::Memcpy(Rows + Part * PlacementFloats * 2 + PlacementFloats, Previous.GetData() + Part * PlacementFloats, PlacementFloats * sizeof(float));
			}
			RHICmdList.UnlockBuffer(Parts);
		}

		void AddDraw(FMeshElementCollector& Collector, int32 ViewIndex) const
		{
			FMeshBatch& Batch = Collector.AllocateMesh();
			Batch.VertexFactory = &Factory;
			Batch.MaterialRenderProxy = MaterialProxy;
			Batch.Type = PT_TriangleList;
			Batch.DepthPriorityGroup = SDPG_World;
			Batch.bCanApplyViewModeOverrides = false;
			Batch.CastShadow = true;
			Batch.ReverseCulling = IsLocalToWorldDeterminantNegative();
			FMeshBatchElement& Element = Batch.Elements[0];
			Element.IndexBuffer = &Indices;
			Element.FirstIndex = 0;
			Element.NumPrimitives = static_cast<uint32>(Mesh->Indices.Num() / 3);
			Element.NumInstances = 1;
			Element.MinVertexIndex = 0;
			Element.MaxVertexIndex = static_cast<uint32>(Mesh->Vertices.Num() - 1);
			Element.UserData = &Draw;
			Collector.AddMesh(ViewIndex, Batch);
		}

		FMeshRef Mesh;
		FCreatureVertices Vertices;
		FCreatureIndices Indices;
		FVoxelCreatureVertexFactory Factory;
		FMaterialRelevance Relevance;
		const FMaterialRenderProxy* MaterialProxy = nullptr;
		/** The newest pose the game sent, and the one before it. */
		TArray<float> Pose;
		TArray<float> Previous;
		FBufferRHIRef Parts;
		FShaderResourceViewRHIRef PartsView;
		FVoxelCreatureDrawData Draw;
		bool bUploaded = false;
	};
}

UVoxelCreatureMeshComponent::UVoxelCreatureMeshComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCanEverAffectNavigation(false);
	bVisibleInRayTracing = false;
}

void UVoxelCreatureMeshComponent::SetParts(const TArray<FVoxelPartMesh>& Parts, const TArray<FVector>& RestJoints)
{
	TSharedRef<FVoxelCreatureMeshData, ESPMode::ThreadSafe> Data = MakeShared<FVoxelCreatureMeshData, ESPMode::ThreadSafe>();
	Data->PartCount = Parts.Num();
	FBox Rest(ForceInit);
	PartBounds.Reset(Parts.Num());
	for (int32 Part = 0; Part < Parts.Num(); ++Part)
	{
		const FVoxelPartMesh& Piece = Parts[Part];
		const uint32 First = static_cast<uint32>(Data->Vertices.Num());
		const FVector Joint = RestJoints.IsValidIndex(Part) ? RestJoints[Part] : FVector::ZeroVector;
		PartBounds.Add(FBox(Piece.Vertices));
		for (int32 Index = 0; Index < Piece.Vertices.Num(); ++Index)
		{
			FVoxelCreatureVertex& Vertex = Data->Vertices.AddDefaulted_GetRef();
			Vertex.Position = FVector3f(Piece.Vertices[Index]);
			Vertex.Part = static_cast<uint32>(Part);
			Vertex.Normal = Piece.Normals.IsValidIndex(Index) ? FVector3f(Piece.Normals[Index]) : FVector3f::UpVector;
			Vertex.Color = Piece.Colors.IsValidIndex(Index) ? Piece.Colors[Index] : FColor::White;
			Rest += Joint + Piece.Vertices[Index];
		}
		for (const int32 Corner : Piece.Triangles)
		{
			Data->Indices.Add(First + static_cast<uint32>(Corner));
		}
	}
	Data->Bounds = Rest.IsValid ? Rest.ExpandBy(Rest.GetSize().GetMax() * PoseReach) : FBox(FVector(-50.0), FVector(50.0));
	Mesh = Data;
	// New clothes keep the pose; another creature's parts wait for theirs.
	if (Pose.Num() != Data->PartCount * PlacementFloats)
	{
		Pose.Reset();
		Placements.Reset();
	}
	UpdateBounds();
	MarkRenderStateDirty();
}

void UVoxelCreatureMeshComponent::SetPose(const TArray<FTransform>& NewPlacements)
{
	Pose.Reset(NewPlacements.Num() * PlacementFloats);
	for (const FTransform& Placement : NewPlacements)
	{
		AppendRows(Pose, Placement);
	}
	Placements = NewPlacements;
	MarkRenderDynamicDataDirty();
}

void UVoxelCreatureMeshComponent::GetPartBoxes(TArray<FVoxelPartBox>& Out) const
{
	if (Placements.Num() != PartBounds.Num()) { return; }
	const FTransform& Body = GetComponentTransform();
	for (int32 Part = 0; Part < Placements.Num(); ++Part)
	{
		if (PartBounds[Part].IsValid) { Out.Add({Placements[Part] * Body, PartBounds[Part]}); }
	}
}

void UVoxelCreatureMeshComponent::SendRenderDynamicData_Concurrent()
{
	Super::SendRenderDynamicData_Concurrent();
	if (!SceneProxy)
	{
		return;
	}
	ENQUEUE_RENDER_COMMAND(VoxelCreaturePose)([Proxy = static_cast<FVoxelCreatureSceneProxy*>(SceneProxy), NewPose = Pose](FRHICommandListImmediate& RHICmdList) mutable
	{
		Proxy->SetPose_RenderThread(RHICmdList, MoveTemp(NewPose));
	});
}

FPrimitiveSceneProxy* UVoxelCreatureMeshComponent::CreateSceneProxy()
{
	return Mesh && Mesh->PartCount > 0 && !Mesh->Indices.IsEmpty() ? new FVoxelCreatureSceneProxy(this, Mesh.ToSharedRef(), Pose) : nullptr;
}

FBoxSphereBounds UVoxelCreatureMeshComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	const FBox Local = Mesh ? Mesh->Bounds : FBox(FVector(-50.0), FVector(50.0));
	return FBoxSphereBounds(Local).TransformBy(LocalToWorld);
}
