#pragma once

#include "Horizon/VoxelHorizonCore.h"
#include "LocalVertexFactory.h"
#include "RenderResource.h"

/** Rebuildable GPU streams backed by one immutable tile mesh. */
class FVoxelHorizonBuffers final : public FLocalVertexFactory
{
public:
	FVoxelHorizonBuffers(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> InMesh, ERHIFeatureLevel::Type Level);
	void Initialize();
	void Release();
	void InitRHI(FRHICommandListBase& RHICmdList) override;
	void ReleaseRHI() override;
	const FIndexBuffer* GetIndexBuffer() const { return &Indices; }

private:
	class FPreVertexBuffer final : public FVertexBufferWithSRV
	{
	public:
		FPreVertexBuffer() { SetInitPhase(EInitPhase::Pre); }
	};
	class FPreIndexBuffer final : public FIndexBuffer
	{
	public:
		FPreIndexBuffer() { SetInitPhase(EInitPhase::Pre); }
	};

	void InitPositions(FRHICommandListBase& RHICmdList);
	void InitTangents(FRHICommandListBase& RHICmdList);
	void InitUVs(FRHICommandListBase& RHICmdList);
	void InitColors(FRHICommandListBase& RHICmdList);
	void InitIndices(FRHICommandListBase& RHICmdList);
	void BindBuffers();
	int64 RequestedBytes() const;

	TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh;
	FPreVertexBuffer Positions;
	FPreVertexBuffer Tangents;
	FPreVertexBuffer UVs;
	FPreVertexBuffer Colors;
	FPreIndexBuffer Indices;
};
