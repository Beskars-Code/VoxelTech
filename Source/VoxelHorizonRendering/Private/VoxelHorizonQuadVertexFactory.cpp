#include "VoxelHorizonQuadVertexFactory.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "MaterialDomain.h"
#include "MaterialShared.h"
#include "MeshBatch.h"
#include "MeshDrawShaderBindings.h"
#include "MeshMaterialShader.h"
#include "RHIResourceUtils.h"
#include "VoxelHorizonQuad.h"

namespace
{
	/** Numbers the corners of one piece: corner i of quad j is 4 * j + i. */
	class FPieceCorners : public FVertexBuffer
	{
	public:
		void InitRHI(FRHICommandListBase& RHICmdList) override
		{
			TArray<uint32> Corners;
			for (uint32 Corner = 0; Corner < FVoxelHorizonQuadVertexFactory::VerticesPerPiece; ++Corner) { Corners.Add(Corner); }
			VertexBufferRHI = UE::RHIResourceUtils::CreateVertexBufferFromArray(RHICmdList, TEXT("VoxelHorizonPieceCorners"),
				EBufferUsageFlags::Static, TConstArrayView<uint32>(Corners));
		}
	};

	/** Two triangles per quad of a piece, wound as the near terrain's mesher winds its quads. */
	class FPieceIndices : public FIndexBuffer
	{
	public:
		void InitRHI(FRHICommandListBase& RHICmdList) override
		{
			TArray<uint16> Indices;
			for (uint16 Quad = 0; Quad < VoxelHorizonDraw::PieceQuads; ++Quad)
			{
				const uint16 First = Quad * 4;
				Indices.Append({First, uint16(First + 1), uint16(First + 2), First, uint16(First + 2), uint16(First + 3)});
			}
			IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(RHICmdList, TEXT("VoxelHorizonPieceIndices"),
				EBufferUsageFlags::Static, TConstArrayView<uint16>(Indices));
		}
	};

	TGlobalResource<FPieceCorners> PieceCorners;
	TGlobalResource<FPieceIndices> PieceIndices;
}

static_assert(FVoxelHorizonQuadVertexFactory::VerticesPerPiece == VoxelHorizonDraw::PieceQuads * 4);

IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FVoxelHorizonVertexParameters, "VoxelHorizonVF");

/** Binds each draw's VoxelHorizonVF uniform buffer, which holds everything the shader reads. */
class FVoxelHorizonQuadVertexFactoryShaderParameters : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FVoxelHorizonQuadVertexFactoryShaderParameters, NonVirtual);

public:
	void Bind(const FShaderParameterMap& ParameterMap) {}

	void GetElementShaderBindings(const FSceneInterface* Scene, const FSceneView* View,
		const FMeshMaterialShader* Shader, EVertexInputStreamType InputStreamType,
		ERHIFeatureLevel::Type FeatureLevel, const FVertexFactory* VertexFactory,
		const FMeshBatchElement& BatchElement, FMeshDrawSingleShaderBindings& ShaderBindings,
		FVertexInputStreamArray& VertexStreams) const
	{
		const auto* Draw = static_cast<const FVoxelHorizonDrawData*>(BatchElement.UserData);
		check(Draw);
		ShaderBindings.Add(Shader->GetUniformBufferParameter<FVoxelHorizonVertexParameters>(), Draw->Parameters);
	}
};

IMPLEMENT_TYPE_LAYOUT(FVoxelHorizonQuadVertexFactoryShaderParameters);

FVoxelHorizonQuadVertexFactory::FVoxelHorizonQuadVertexFactory(ERHIFeatureLevel::Type FeatureLevel)
	: FVertexFactory(FeatureLevel) {}

const FIndexBuffer& FVoxelHorizonQuadVertexFactory::GetIndexBuffer()
{
	return PieceIndices;
}

void FVoxelHorizonQuadVertexFactory::InitRHI(FRHICommandListBase& RHICmdList)
{
	FVertexDeclarationElementList Elements;
	Elements.Add(AccessStreamComponent(FVertexStreamComponent(&PieceCorners, 0, sizeof(uint32), VET_UInt), 0));
	InitDeclaration(Elements);
}

bool FVoxelHorizonQuadVertexFactory::ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters)
{
	// Only the far terrain materials, which say so with the Virtual Heightfield Mesh usage nothing else here sets, and
	// the default material Unreal draws with while they compile.
	const auto& Material = Parameters.MaterialParameters;
	return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5)
		&& Material.MaterialDomain == MD_Surface
		&& (Material.bIsUsedWithVirtualHeightfieldMesh || Material.bIsSpecialEngineMaterial);
}

IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FVoxelHorizonQuadVertexFactory, SF_Vertex, FVoxelHorizonQuadVertexFactoryShaderParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(FVoxelHorizonQuadVertexFactory, "/VoxelHorizon/Private/VoxelHorizonQuadVertexFactory.ush",
	EVertexFactoryFlags::UsedWithMaterials | EVertexFactoryFlags::SupportsDynamicLighting);
