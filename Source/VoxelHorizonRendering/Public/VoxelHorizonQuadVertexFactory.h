#pragma once

#include "ShaderParameterMacros.h"
#include "VertexFactory.h"
#include "VoxelHorizonQuad.h"

/** What one far terrain draw reads, for one view and one frame (the shader's VoxelHorizonVF). */
BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FVoxelHorizonVertexParameters, VOXELHORIZONRENDERING_API)
	/** The shared quad buffer: node headers and their quads (VoxelHorizonQuad.h). */
	SHADER_PARAMETER_SRV(Buffer<uint2>, Quads)
	/** Canonical faces' four neighbor tiles and blend/rotation flags, indexed by quad slot. */
	SHADER_PARAMETER_SRV(Buffer<uint4>, Surfaces)
	/** Each resident tile's disjoint interval in the stable world-space detail transition. */
	SHADER_PARAMETER_SRV(Buffer<float2>, Fades)
	/** This draw's pieces: two words per piece, its first quad slot and its header and count. */
	SHADER_PARAMETER_SRV(Buffer<uint>, Pieces)
	/** The view's origin, floored to blocks (x east, y up, z south). */
	SHADER_PARAMETER(FIntVector4, CameraBlock)
	/** What is left of the view's origin past CameraBlock, in blocks; w, the share of its distance far terrain is pulled toward the camera. */
	SHADER_PARAMETER(FVector4f, CameraFraction)
	/** Where CameraBlock lies in the view's translated world, in centimeters on Unreal's axes. */
	SHADER_PARAMETER(FVector4f, TranslatedBlockOrigin)
	/** x, the planet's radius and y, how far the world stays flat, in blocks (a radius of 0 keeps it flat); z, 1 to color
	 *  far terrain by detail level (voxel.Horizon.Debug 32). */
	SHADER_PARAMETER(FVector4f, Planet)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

/** One draw's uniform buffer, passed as FMeshBatchElement::UserData. */
struct FVoxelHorizonDrawData
{
	TUniformBufferRef<FVoxelHorizonVertexParameters> Parameters;
};

/**
 * Draws far terrain pieces: each instance is one piece of up to 32 quads read from the shared quad buffer, so one
 * draw holds the pieces of every visible node (Voxy's single draw). Its vertex stream only numbers the 128
 * corners of a piece.
 */
class VOXELHORIZONRENDERING_API FVoxelHorizonQuadVertexFactory final : public FVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FVoxelHorizonQuadVertexFactory);

public:
	explicit FVoxelHorizonQuadVertexFactory(ERHIFeatureLevel::Type FeatureLevel);

	/** The index buffer of one piece: two triangles per quad. */
	static const FIndexBuffer& GetIndexBuffer();
	static constexpr uint32 VerticesPerPiece = VoxelHorizonDraw::PieceQuads * 4;
	static constexpr uint32 TrianglesPerPiece = VoxelHorizonDraw::PieceQuads * 2;

	void InitRHI(FRHICommandListBase& RHICmdList) override;

	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters);
};
