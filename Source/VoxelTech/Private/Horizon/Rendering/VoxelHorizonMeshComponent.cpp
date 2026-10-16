#include "Horizon/Rendering/VoxelHorizonMeshComponent.h"

#include "Horizon/Rendering/VoxelHorizonBuffers.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"

namespace
{
	void AddBounds(FBox& Bounds, const FVoxelHorizonMesh& Mesh)
	{
		for (const auto& Vertex : Mesh.Vertices)
		{
			Bounds += FVector(Vertex.Position);
			Bounds += FVector(Vertex.Position) + FVector(0, 0, Vertex.UV.X);
		}
	}

	struct FHorizonSection
	{
		FVoxelHorizonBuffers Factory;
		FMaterialRenderProxy* Material;
		uint32 Vertices;
		uint32 Primitives;
		uint16 MaterialIndex;

		FHorizonSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh, UMaterialInterface* SourceMaterial,
			ERHIFeatureLevel::Type Level, uint16 Index)
			: Factory(Mesh, Level), Material(SourceMaterial->GetRenderProxy()),
			  Vertices(Mesh->Vertices.Num()), Primitives(Mesh->Triangles.Num() / 3), MaterialIndex(Index)
		{
			Factory.Initialize();
		}

		~FHorizonSection()
		{
			Factory.Release();
		}
	};

	class FVoxelHorizonSceneProxy final : public FPrimitiveSceneProxy
	{
	public:
		FVoxelHorizonSceneProxy(UVoxelHorizonMeshComponent* Component, TSharedRef<const FVoxelHorizonMeshes, ESPMode::ThreadSafe> Meshes)
			: FPrimitiveSceneProxy(Component), Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform()))
		{
			AddSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe>(Meshes, &Meshes->Solid), Component->GetMaterial(0), 0);
			AddSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe>(Meshes, &Meshes->Water), Component->GetMaterial(1), 1);
		}

		SIZE_T GetTypeHash() const override
		{
			static size_t Unique;
			return reinterpret_cast<SIZE_T>(&Unique);
		}

		void DrawStaticElements(FStaticPrimitiveDrawInterface* PDI) override
		{
			for (const auto& Section : Sections)
			{
				FMeshBatch Mesh;
				Mesh.VertexFactory = &Section->Factory;
				Mesh.MaterialRenderProxy = Section->Material;
				Mesh.ReverseCulling = IsLocalToWorldDeterminantNegative();
				Mesh.Type = PT_TriangleList;
				Mesh.DepthPriorityGroup = SDPG_World;
				Mesh.MeshIdInPrimitive = Section->MaterialIndex;
				Mesh.LODIndex = 0;
				FMeshBatchElement& Element = Mesh.Elements[0];
				Element.IndexBuffer = Section->Factory.GetIndexBuffer();
				Element.FirstIndex = 0;
				Element.NumPrimitives = Section->Primitives;
				Element.MinVertexIndex = 0;
				Element.MaxVertexIndex = Section->Vertices - 1;
				PDI->DrawMesh(Mesh, FLT_MAX);
			}
		}

		FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bStaticRelevance = true;
			Result.bRenderInMainPass = ShouldRenderInMainPass();
			Result.bRenderCustomDepth = ShouldRenderCustomDepth();
			Relevance.SetPrimitiveViewRelevance(Result);
			// Far tiles only move during their quarter-second settle: camera motion from depth is enough,
			// so they skip the velocity pass, which would draw every tile a second time.
			Result.bVelocityRelevance = false;
			return Result;
		}

		bool CanBeOccluded() const override { return !Relevance.bDisableDepthTest; }
		uint32 GetMemoryFootprint() const override { return sizeof(*this) + FPrimitiveSceneProxy::GetAllocatedSize(); }

	private:
		void AddSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh, UMaterialInterface* Material, uint16 Index)
		{
			if (Mesh->Triangles.IsEmpty()) { return; }
			if (!Material) { Material = UMaterial::GetDefaultMaterial(MD_Surface); }
			Sections.Add(MakeUnique<FHorizonSection>(Mesh, Material, GetScene().GetFeatureLevel(), Index));
		}

		FMaterialRelevance Relevance;
		TArray<TUniquePtr<FHorizonSection>> Sections;
	};
}

UVoxelHorizonMeshComponent::UVoxelHorizonMeshComponent()
	: Data(MakeShared<FVoxelHorizonMeshes, ESPMode::ThreadSafe>())
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCanEverAffectNavigation(false);
}

void UVoxelHorizonMeshComponent::SetMeshes(FVoxelHorizonMeshes&& Meshes)
{
	Data = MakeShared<FVoxelHorizonMeshes, ESPMode::ThreadSafe>(MoveTemp(Meshes));
	FBox LocalBox(ForceInit);
	AddBounds(LocalBox, Data->Solid);
	AddBounds(LocalBox, Data->Water);
	LocalBounds = FBoxSphereBounds(LocalBox);
	UpdateBounds();
	MarkRenderStateDirty();
}

FPrimitiveSceneProxy* UVoxelHorizonMeshComponent::CreateSceneProxy()
{
	if (Data->Solid.Triangles.IsEmpty() && Data->Water.Triangles.IsEmpty()) { return nullptr; }
	return new FVoxelHorizonSceneProxy(this, Data);
}

void UVoxelHorizonMeshComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	// Queued render resources retain their immutable snapshot after this reference is dropped.
	Data = MakeShared<FVoxelHorizonMeshes, ESPMode::ThreadSafe>();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

FBoxSphereBounds UVoxelHorizonMeshComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	FBoxSphereBounds Result = LocalBounds.TransformBy(LocalToWorld);
	Result.BoxExtent *= BoundsScale;
	Result.SphereRadius *= BoundsScale;
	return Result;
}
