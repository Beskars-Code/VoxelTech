#include "VoxelCreatureVertexFactory.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "MaterialDomain.h"
#include "MaterialShared.h"
#include "MeshBatch.h"
#include "MeshDrawShaderBindings.h"
#include "MeshMaterialShader.h"
#include "RenderUtils.h"

IMPLEMENT_GLOBAL_SHADER_PARAMETER_STRUCT(FVoxelCreatureVertexParameters, "VoxelCreatureVF");

/** Binds each draw's VoxelCreatureVF uniform buffer: the parts' placements. */
class FVoxelCreatureVertexFactoryShaderParameters : public FVertexFactoryShaderParameters
{
	DECLARE_TYPE_LAYOUT(FVoxelCreatureVertexFactoryShaderParameters, NonVirtual);

public:
	void Bind(const FShaderParameterMap& ParameterMap) {}

	void GetElementShaderBindings(const FSceneInterface* Scene, const FSceneView* View,
		const FMeshMaterialShader* Shader, EVertexInputStreamType InputStreamType,
		ERHIFeatureLevel::Type FeatureLevel, const FVertexFactory* VertexFactory,
		const FMeshBatchElement& BatchElement, FMeshDrawSingleShaderBindings& ShaderBindings,
		FVertexInputStreamArray& VertexStreams) const
	{
		const auto* Draw = static_cast<const FVoxelCreatureDrawData*>(BatchElement.UserData);
		check(Draw);
		ShaderBindings.Add(Shader->GetUniformBufferParameter<FVoxelCreatureVertexParameters>(), Draw->Parameters);
	}
};

IMPLEMENT_TYPE_LAYOUT(FVoxelCreatureVertexFactoryShaderParameters);

FVoxelCreatureVertexFactory::FVoxelCreatureVertexFactory(ERHIFeatureLevel::Type FeatureLevel, const FVertexBuffer& InVertices)
	: FVertexFactory(FeatureLevel), Vertices(InVertices) {}

void FVoxelCreatureVertexFactory::InitRHI(FRHICommandListBase& RHICmdList)
{
	constexpr uint32 Stride = sizeof(FVoxelCreatureVertex);
	FVertexDeclarationElementList Elements;
	Elements.Add(AccessStreamComponent(FVertexStreamComponent(&Vertices, STRUCT_OFFSET(FVoxelCreatureVertex, Position), Stride, VET_Float3), 0));
	Elements.Add(AccessStreamComponent(FVertexStreamComponent(&Vertices, STRUCT_OFFSET(FVoxelCreatureVertex, Part), Stride, VET_UInt), 1));
	Elements.Add(AccessStreamComponent(FVertexStreamComponent(&Vertices, STRUCT_OFFSET(FVoxelCreatureVertex, Normal), Stride, VET_Float3), 2));
	Elements.Add(AccessStreamComponent(FVertexStreamComponent(&Vertices, STRUCT_OFFSET(FVoxelCreatureVertex, Color), Stride, VET_Color), 3));
	AddPrimitiveIdStreamElement(EVertexInputStreamType::Default, Elements, 4, 4);
	InitDeclaration(Elements);
}

bool FVoxelCreatureVertexFactory::ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters)
{
	// Only the creature material, which says so with the Geometry Cache usage nothing else here sets
	// (Tools/assets/setup_editor_assets.py), and the default material Unreal draws with while it compiles.
	const auto& Material = Parameters.MaterialParameters;
	return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5)
		&& Material.MaterialDomain == MD_Surface
		&& (Material.bIsUsedWithGeometryCache || Material.bIsSpecialEngineMaterial);
}

void FVoxelCreatureVertexFactory::ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FVertexFactory::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	const bool bUseGPUScene = UseGPUScene(Parameters.Platform) && GetMaxSupportedFeatureLevel(Parameters.Platform) > ERHIFeatureLevel::ES3_1;
	OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), Parameters.VertexFactoryType->SupportsPrimitiveIdStream() && bUseGPUScene);
}

IMPLEMENT_VERTEX_FACTORY_PARAMETER_TYPE(FVoxelCreatureVertexFactory, SF_Vertex, FVoxelCreatureVertexFactoryShaderParameters);
IMPLEMENT_VERTEX_FACTORY_TYPE(FVoxelCreatureVertexFactory, "/VoxelCreature/Private/VoxelCreatureVertexFactory.ush",
	EVertexFactoryFlags::UsedWithMaterials | EVertexFactoryFlags::SupportsDynamicLighting | EVertexFactoryFlags::SupportsPrimitiveIdStream);
