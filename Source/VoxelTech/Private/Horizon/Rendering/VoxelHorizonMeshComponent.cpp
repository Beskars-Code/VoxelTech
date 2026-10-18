#include "Horizon/Rendering/VoxelHorizonMeshComponent.h"

#include "Horizon/Rendering/VoxelHorizonBuffers.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"

namespace
{
	FBox FaceBounds(const FVoxelHorizonFace& Face, const FVoxelHorizonGrid& Grid)
	{
		const float Stride = Grid.CellStrideBlocks;
		const uint32 Axis = ((Face.Origin >> 16) & 255u) / 2;
		const double U = (Face.Extent & 65535u) * Stride;
		const double V = Face.Extent >> 16;
		const FVector Extents[] = {{0, U, V}, {U, V * Stride, 0}, {U, 0, V}};
		FVector Min((Face.Origin & 255u) * Stride, ((Face.Origin >> 8) & 255u) * Stride,
			Face.HeightAndTile & 65535u);
		FVector Max = Min + Extents[Axis];
		Min.X = FMath::Clamp(Min.X, double(Grid.ClipMinXZBlocks.X), double(Grid.ClipMaxXZBlocks.X));
		Min.Y = FMath::Clamp(Min.Y, double(Grid.ClipMinXZBlocks.Y), double(Grid.ClipMaxXZBlocks.Y));
		Max.X = FMath::Clamp(Max.X, double(Grid.ClipMinXZBlocks.X), double(Grid.ClipMaxXZBlocks.X));
		Max.Y = FMath::Clamp(Max.Y, double(Grid.ClipMinXZBlocks.Y), double(Grid.ClipMaxXZBlocks.Y));
		return FBox(Min * 100.0, Max * 100.0);
	}

	void AddBounds(FBox& Bounds, const FVoxelHorizonMesh& Mesh, const FVoxelHorizonGrid& Grid)
	{
		for (const FVoxelHorizonFace& Face : Mesh.Faces)
		{
			const FBox FaceBox = FaceBounds(Face, Grid);
			const FVector Size = FaceBox.GetSize();
			if (Size.X * Size.Y + Size.X * Size.Z + Size.Y * Size.Z > 0) { Bounds += FaceBox; }
		}
	}

	struct FHorizonSection
	{
		FVoxelHorizonBuffers Buffers;
		FMaterialRenderProxy* Material;
		uint32 Faces;
		uint16 MaterialIndex;

		FHorizonSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh, UMaterialInterface* SourceMaterial,
			const FVoxelHorizonGrid& Grid, ERHIFeatureLevel::Type Level, uint16 Index)
			: Buffers(Mesh, Grid, Level), Material(SourceMaterial->GetRenderProxy()),
			  Faces(Mesh->Faces.Num()), MaterialIndex(Index)
		{
			Buffers.Initialize();
		}

		~FHorizonSection()
		{
			Buffers.Release();
		}
	};

	class FVoxelHorizonSceneProxy final : public FPrimitiveSceneProxy
	{
	public:
		FVoxelHorizonSceneProxy(UVoxelHorizonMeshComponent* Component, TSharedRef<const FVoxelHorizonMeshes, ESPMode::ThreadSafe> Meshes)
			: FPrimitiveSceneProxy(Component), Relevance(Component->GetMaterialRelevance(GetScene().GetShaderPlatform()))
		{
			AddSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe>(Meshes, &Meshes->Solid), Component->GetMaterial(0), Meshes->Grid, 0);
			AddSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe>(Meshes, &Meshes->Cutout), Component->GetMaterial(1), Meshes->Grid, 1);
			AddSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe>(Meshes, &Meshes->Water), Component->GetMaterial(2), Meshes->Grid, 2);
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
				Mesh.VertexFactory = Section->Buffers.GetVertexFactory();
				Mesh.MaterialRenderProxy = Section->Material;
				Mesh.ReverseCulling = IsLocalToWorldDeterminantNegative();
				Mesh.Type = PT_TriangleList;
				Mesh.DepthPriorityGroup = SDPG_World;
				Mesh.MeshIdInPrimitive = Section->MaterialIndex;
				Mesh.LODIndex = 0;
				FMeshBatchElement& Element = Mesh.Elements[0];
				Element.IndexBuffer = Section->Buffers.GetIndexBuffer();
				Element.PrimitiveUniformBuffer = GetUniformBuffer();
				Element.FirstIndex = 0;
				Element.NumPrimitives = 2;
				Element.NumInstances = Section->Faces;
				Element.MinVertexIndex = 0;
				Element.MaxVertexIndex = 3;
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
			// Tiles are static; camera motion from depth needs no second geometry draw.
			Result.bVelocityRelevance = false;
			return Result;
		}

		bool CanBeOccluded() const override { return !Relevance.bDisableDepthTest; }
		uint32 GetMemoryFootprint() const override { return sizeof(*this) + FPrimitiveSceneProxy::GetAllocatedSize(); }

	private:
		void AddSection(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh, UMaterialInterface* Material,
			const FVoxelHorizonGrid& Grid, uint16 Index)
		{
			if (Mesh->Faces.IsEmpty()) { return; }
			if (!Material) { Material = UMaterial::GetDefaultMaterial(MD_Surface); }
			Sections.Add(MakeUnique<FHorizonSection>(Mesh, Material, Grid, GetScene().GetFeatureLevel(), Index));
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
	AddBounds(LocalBox, Data->Solid, Data->Grid);
	AddBounds(LocalBox, Data->Cutout, Data->Grid);
	AddBounds(LocalBox, Data->Water, Data->Grid);
	LocalBounds = FBoxSphereBounds(LocalBox);
	UpdateBounds();
	MarkRenderStateDirty();
}

FPrimitiveSceneProxy* UVoxelHorizonMeshComponent::CreateSceneProxy()
{
	if (Data->Solid.Faces.IsEmpty() && Data->Cutout.Faces.IsEmpty() && Data->Water.Faces.IsEmpty()) { return nullptr; }
	return new FVoxelHorizonSceneProxy(this, Data);
}

void UVoxelHorizonMeshComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	// Queued render resources retain their immutable snapshot after this reference is dropped.
	Data = MakeShared<FVoxelHorizonMeshes, ESPMode::ThreadSafe>();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

void UVoxelHorizonMeshComponent::OnUnregister()
{
	Super::OnUnregister();
	const AActor* Owner = GetOwner();
	if (!Owner) { return; }
	if (!Owner->IsActorBeingDestroyed()) { return; }
	// DestroyActor unregisters before GC; old scene proxies keep their own charged snapshot references.
	Data = MakeShared<FVoxelHorizonMeshes, ESPMode::ThreadSafe>();
}

FBoxSphereBounds UVoxelHorizonMeshComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	FBoxSphereBounds Result = LocalBounds.TransformBy(LocalToWorld);
	Result.BoxExtent *= BoundsScale;
	Result.SphereRadius *= BoundsScale;
	return Result;
}
