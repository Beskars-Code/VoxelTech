#pragma once

#include "VertexFactory.h"
#include "VoxelHorizonFace.h"

/** Draws an immutable face stream as instances of one shared quad. */
class VOXELHORIZONRENDERING_API FVoxelHorizonFaceVertexFactory final : public FVertexFactory
{
	DECLARE_VERTEX_FACTORY_TYPE(FVoxelHorizonFaceVertexFactory);

public:
	// The immutable face buffer must outlive this factory and initialize before it.
	FVoxelHorizonFaceVertexFactory(ERHIFeatureLevel::Type FeatureLevel,
		const FVertexBuffer& FaceBuffer, const FVoxelHorizonGrid& Grid);

	const FIndexBuffer* GetIndexBuffer() const;
	void InitRHI(FRHICommandListBase& RHICmdList) override;
	void ReleaseRHI() override;

	static bool ShouldCompilePermutation(const FVertexFactoryShaderPermutationParameters& Parameters);

private:
	friend class FVoxelHorizonFaceVertexFactoryShaderParameters;

	const FVertexBuffer& FaceBuffer;
	const FVoxelHorizonGrid Grid;
};
