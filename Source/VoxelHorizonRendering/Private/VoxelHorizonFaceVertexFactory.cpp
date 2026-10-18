#include "VoxelHorizonFaceVertexFactory.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "MaterialDomain.h"
#include "MaterialShared.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "MeshDrawShaderBindings.h"
#include "MeshMaterialShader.h"
#include "RHIResourceUtils.h"
#include "ShaderParameterUtils.h"
#include "VoxelHorizonFace.h"

namespace
{
	class FFaceCorners : public FVertexBuffer
	{
	public:
		void InitRHI(FRHICommandListBase& RHICmdList) override
		{
			const FVector2f Corners[] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
			VertexBufferRHI = UE::RHIResourceUtils::CreateVertexBufferFromArray(RHICmdList,
				TEXT("VoxelHorizonFaceCorners"), EBufferUsageFlags::Static,
				TConstArrayView<FVector2f>(Corners, UE_ARRAY_COUNT(Corners)));
		}
	};

	class FFaceIndices : public FIndexBuffer
	{
	public:
		void InitRHI(FRHICommandListBase& RHICmdList) override
		{
			const uint16 Indices[] = {0, 1, 2, 0, 2, 3};
			IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(RHICmdList,
				TEXT("VoxelHorizonFaceIndices"), EBufferUsageFlags::Static,
				TConstArrayView<uint16>(Indices, UE_ARRAY_COUNT(Indices)));
		}
	};

	TGlobalResource<FFaceCorners> FaceCorners;
	TGlobalResource<FFaceIndices> FaceIndices;
}

class FVoxelHorizonFaceVertexFactoryShaderParameters : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FVoxelHorizonFaceVertexFactoryShaderParameters, NonVirtual);

public:
	void Bind(const FShaderParameterMap& ParameterMap)
	{
		CellStrideParameter.Bind(ParameterMap, TEXT("HorizonCellStrideBlocks"));
		ClipBoundsParameter.Bind(ParameterMap, TEXT("HorizonClipBoundsBlocks"));
	}

	void GetElementShaderBindings(const FSceneInterface* Scene, const FSceneView* View,
		const FMeshMaterialShader* Shader, EVertexInputStreamType InputStreamType,
		ERHIFeatureLevel::Type FeatureLevel, const FVertexFactory* VertexFactory,
		const FMeshBatchElement& BatchElement, FMeshDrawSingleShaderBindings& ShaderBindings,
		FVertexInputStreamArray& VertexStreams) const
	{
		const auto* Factory = static_cast<const FVoxelHorizonFaceVertexFactory*>(VertexFactory);
		const FVoxelHorizonGrid& Grid = Factory->Grid;
		ShaderBindings.Add(CellStrideParameter, Grid.CellStrideBlocks);
		ShaderBindings.Add(ClipBoundsParameter, FVector4f(Grid.ClipMinXZBlocks.X, Grid.ClipMinXZBlocks.Y,
			Grid.ClipMaxXZBlocks.X, Grid.ClipMaxXZBlocks.Y));
	}

private:
	LAYOUT_FIELD(FShaderParameter, CellStrideParameter);
	LAYOUT_FIELD(FShaderParameter, ClipBoundsParameter);
};

IMPLEMENT_TYPE_LAYOUT(FVoxelHorizonFaceVertexFactoryShaderParameters);

FVoxelHorizonFaceVertexFactory::FVoxelHorizonFaceVertexFactory(ERHIFeatureLevel::Type FeatureLevel,
	const FVertexBuffer& InFaceBuffer, const FVoxelHorizonGrid& InGrid)
	: FVertexFactory(FeatureLevel), FaceBuffer(InFaceBuffer), Grid(InGrid) {}

const FIndexBuffer* FVoxelHorizonFaceVertexFactory::GetIndexBuffer() const
{
	return &FaceIndices;
}

void FVoxelHorizonFaceVertexFactory::InitRHI(FRHICommandListBase& RHICmdList)
{
	FVertexDeclarationElementList Elements;
	Elements.Add(AccessStreamComponent(FVertexStreamComponent(&FaceCorners, 0,
		sizeof(FVector2f), VET_Float2), 0));
	for (uint8 Word = 0; Word < 4; ++Word)
	{
		Elements.Add(AccessStreamComponent(FVertexStreamComponent(&FaceBuffer, Word * sizeof(uint32),
			sizeof(FVoxelHorizonFace), VET_UInt, EVertexStreamUsage::Instancing), Word + 1));
	}
	InitDeclaration(Elements);
}

void FVoxelHorizonFaceVertexFactory::ReleaseRHI()
{
	FVertexFactory::ReleaseRHI();
}

bool FVoxelHorizonFaceVertexFactory::ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters)
{
	const auto& Material = Parameters.MaterialParameters;
	return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5)
		&& Material.MaterialDomain == MD_Surface
		&& (Material.ShadingModels.HasOnlyShadingModel(MSM_Unlit) || Material.bIsSpecialEngineMaterial);
}

IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FVoxelHorizonFaceVertexFactory, SF_Vertex, FVoxelHorizonFaceVertexFactoryShaderParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(FVoxelHorizonFaceVertexFactory, "/VoxelHorizon/Private/VoxelHorizonFaceVertexFactory.ush",
	EVertexFactoryFlags::UsedWithMaterials
	| EVertexFactoryFlags::SupportsDynamicLighting
	| EVertexFactoryFlags::SupportsCachingMeshDrawCommands);
