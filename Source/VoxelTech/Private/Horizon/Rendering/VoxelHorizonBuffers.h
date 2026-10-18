#pragma once

#include "Horizon/VoxelHorizonCore.h"
#include "VoxelHorizonFaceVertexFactory.h"

/** One rebuildable packed-face GPU buffer backed by its immutable CPU mesh. */
class FVoxelHorizonBuffers final
{
public:
	FVoxelHorizonBuffers(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh,
		const FVoxelHorizonGrid& Grid, ERHIFeatureLevel::Type Level);
	void Initialize();
	void Release();
	const FVertexFactory* GetVertexFactory() const { return &Factory; }
	const FIndexBuffer* GetIndexBuffer() const { return Factory.GetIndexBuffer(); }

private:
	class FFaceBuffer final : public FVertexBuffer
	{
	public:
		explicit FFaceBuffer(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> InMesh);
		void InitRHI(FRHICommandListBase& RHICmdList) override;

	private:
		TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh;
	};

	FFaceBuffer Faces;
	FVoxelHorizonFaceVertexFactory Factory;
};
