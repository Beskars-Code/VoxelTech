#pragma once

#include "ShaderParameterMacros.h"
#include "VertexFactory.h"

/** One vertex of a creature's mesh: where it is from its part's joint (centimeters, Unreal axes), which part it
 *  belongs to, its normal and its color (alpha below 255 glows, as M_VoxelEntity reads it). */
struct FVoxelCreatureVertex
{
	FVector3f Position;
	uint32 Part = 0;
	FVector3f Normal;
	FColor Color;
};

/** What one creature draw reads (the shader's VoxelCreatureVF). */
BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FVoxelCreatureVertexParameters, VOXELCREATURERENDERING_API)
	/** 24 floats per part: the three rows of its placement now, then the pose's before it, each row 4 floats: from
	 *  the part's own space to the creature's (the primitive's local space), in centimeters. */
	SHADER_PARAMETER_SRV(Buffer<float>, Parts)
	SHADER_PARAMETER(uint32, PartCount)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

/** One draw's uniform buffer, passed as FMeshBatchElement::UserData. */
struct FVoxelCreatureDrawData
{
	TUniformBufferRef<FVoxelCreatureVertexParameters> Parameters;
};

/**
 * Draws a whole creature in one draw: its parts' vertices sit in one buffer, each with its part's number, and the
 * vertex shader moves each by its part's placement, then by the primitive's own transform, so shadows and every
 * other pass place it the same. Last frame's placements give motion vectors, so moving limbs do not smear.
 */
class VOXELCREATURERENDERING_API FVoxelCreatureVertexFactory final : public FVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FVoxelCreatureVertexFactory);

public:
	/** Vertices holds FVoxelCreatureVertex entries and must outlive the factory's resource. */
	FVoxelCreatureVertexFactory(ERHIFeatureLevel::Type FeatureLevel, const FVertexBuffer& InVertices);

	void InitRHI(FRHICommandListBase& RHICmdList) override;

	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters);
	/** Reads each draw's primitive (its transforms) from the GPU scene where the platform has one, which virtual
	 *  shadow maps need to draw it. */
	static void ModifyCompilationEnvironment(const FVertexFactoryShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment);

private:
	const FVertexBuffer& Vertices;
};
