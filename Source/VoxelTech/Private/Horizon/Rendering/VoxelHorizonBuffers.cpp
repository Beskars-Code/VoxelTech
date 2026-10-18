#include "Horizon/Rendering/VoxelHorizonBuffers.h"

#include "RHIResourceUtils.h"

namespace VoxelHorizonBufferLog
{
	DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);
}

FVoxelHorizonBuffers::FFaceBuffer::FFaceBuffer(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> InMesh)
	: Mesh(MoveTemp(InMesh))
{
	SetInitPhase(EInitPhase::Pre);
}

void FVoxelHorizonBuffers::FFaceBuffer::InitRHI(FRHICommandListBase& RHICmdList)
{
	VertexBufferRHI = UE::RHIResourceUtils::CreateVertexBufferFromArray(RHICmdList,
		TEXT("VoxelHorizonFaces"), EBufferUsageFlags::Static, TConstArrayView<FVoxelHorizonFace>(Mesh->Faces));
	UE_LOG(VoxelHorizonBufferLog::LogVoxelTerrain, Verbose,
		TEXT("Horizon buffers: faces %d, canonical %lld bytes, requested %u bytes, retained upload 0 bytes"),
		Mesh->Faces.Num(), Mesh->Bytes(), VertexBufferRHI->GetSize());
}

FVoxelHorizonBuffers::FVoxelHorizonBuffers(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> Mesh,
	const FVoxelHorizonGrid& Grid, ERHIFeatureLevel::Type Level)
	: Faces(MoveTemp(Mesh)), Factory(Level, Faces, Grid) {}

void FVoxelHorizonBuffers::Initialize()
{
	BeginInitResource(&Faces);
	BeginInitResource(&Factory);
}

void FVoxelHorizonBuffers::Release()
{
	Factory.ReleaseResource();
	Faces.ReleaseResource();
}
