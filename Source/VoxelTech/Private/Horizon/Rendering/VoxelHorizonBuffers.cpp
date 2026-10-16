#include "Horizon/Rendering/VoxelHorizonBuffers.h"

#include "Algo/AnyOf.h"
#include "RHIResourceUtils.h"
#include "Rendering/StaticMeshVertexBuffer.h"

namespace VoxelHorizonBufferLog
{
	DEFINE_LOG_CATEGORY_STATIC(LogVoxelTerrain, Log, All);
}

namespace
{
	template <typename Vertex>
	void InitStream(FVertexBufferWithSRV& Stream, FRHICommandListBase& RHICmdList, const TArray<Vertex>& Values, EPixelFormat Format)
	{
		Stream.VertexBufferRHI = UE::RHIResourceUtils::CreateVertexBufferFromArray(RHICmdList, TEXT("VoxelHorizon"),
			EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource, TConstArrayView<Vertex>(Values));
		Stream.ShaderResourceViewRHI = RHICmdList.CreateShaderResourceView(Stream.VertexBufferRHI,
			FRHIViewDesc::CreateBufferSRV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(Format));
	}
}

FVoxelHorizonBuffers::FVoxelHorizonBuffers(TSharedRef<const FVoxelHorizonMesh, ESPMode::ThreadSafe> InMesh, ERHIFeatureLevel::Type Level)
	: FLocalVertexFactory(Level, "FVoxelHorizonSceneProxy"), Mesh(MoveTemp(InMesh)) {}

void FVoxelHorizonBuffers::Initialize()
{
	FRenderResource* Buffers[] = {&Positions, &Tangents, &UVs, &Colors, &Indices};
	for (FRenderResource* Buffer : Buffers) { BeginInitResource(Buffer); }
	BeginInitResource(this);
}

void FVoxelHorizonBuffers::Release()
{
	ReleaseResource();
	FRenderResource* Buffers[] = {&Positions, &Tangents, &UVs, &Colors, &Indices};
	for (FRenderResource* Buffer : Buffers) { Buffer->ReleaseResource(); }
}

void FVoxelHorizonBuffers::InitRHI(FRHICommandListBase& RHICmdList)
{
	InitPositions(RHICmdList);
	InitTangents(RHICmdList);
	InitUVs(RHICmdList);
	InitColors(RHICmdList);
	InitIndices(RHICmdList);
	BindBuffers();
	FLocalVertexFactory::InitRHI(RHICmdList);
	UE_LOG(VoxelHorizonBufferLog::LogVoxelTerrain, Verbose,
		TEXT("Horizon buffers: vertices %d, indices %d, canonical %lld bytes, requested %lld bytes, retained upload 0 bytes"),
		Mesh->Vertices.Num(), Mesh->Triangles.Num(), Mesh->Bytes(), RequestedBytes());
}

void FVoxelHorizonBuffers::ReleaseRHI()
{
	FLocalVertexFactory::ReleaseRHI();
	Data = FDataType{};
	Positions.ReleaseRHI();
	Tangents.ReleaseRHI();
	UVs.ReleaseRHI();
	Colors.ReleaseRHI();
	Indices.ReleaseRHI();
}

void FVoxelHorizonBuffers::InitPositions(FRHICommandListBase& RHICmdList)
{
	TArray<FVector3f> Values;
	Values.Reserve(Mesh->Vertices.Num());
	for (const auto& Vertex : Mesh->Vertices) { Values.Add(Vertex.Position); }
	InitStream(Positions, RHICmdList, Values, PF_R32_FLOAT);
}

void FVoxelHorizonBuffers::InitTangents(FRHICommandListBase& RHICmdList)
{
	TArray<TStaticMeshVertexTangentDatum<FPackedNormal>> Values;
	Values.Reserve(Mesh->Vertices.Num());
	for (const auto& Vertex : Mesh->Vertices)
	{
		auto& Value = Values.AddDefaulted_GetRef();
		Value.SetTangents(Vertex.Tangent.ToFVector3f(), FVector3f(GenerateYAxis(Vertex.Tangent, Vertex.Normal)), Vertex.Normal.ToFVector3f());
	}
	InitStream(Tangents, RHICmdList, Values, PF_R8G8B8A8_SNORM);
}

void FVoxelHorizonBuffers::InitUVs(FRHICommandListBase& RHICmdList)
{
	TArray<FVector2DHalf> Values;
	Values.Reserve(Mesh->Vertices.Num() + 1);
	for (const auto& Vertex : Mesh->Vertices) { Values.Add(FVector2DHalf(Vertex.UV)); }
	Values.Add(FVector2DHalf(FVector2f::ZeroVector));
	InitStream(UVs, RHICmdList, Values, PF_G16R16F);
}

void FVoxelHorizonBuffers::InitColors(FRHICommandListBase& RHICmdList)
{
	TArray<FColor> Values;
	Values.Reserve(Mesh->Vertices.Num());
	for (const auto& Vertex : Mesh->Vertices) { Values.Add(Vertex.Color); }
	InitStream(Colors, RHICmdList, Values, PF_R8G8B8A8);
}

void FVoxelHorizonBuffers::InitIndices(FRHICommandListBase& RHICmdList)
{
	constexpr EBufferUsageFlags Flags = EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource;
	if (Algo::AnyOf(Mesh->Triangles, [](uint32 Index) { return Index > MAX_uint16; }))
	{
		Indices.IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(RHICmdList, TEXT("VoxelHorizonIndices"), Flags,
			TConstArrayView<uint32>(Mesh->Triangles));
		return;
	}
	TArray<uint16> Values;
	Values.Reserve(Mesh->Triangles.Num());
	for (uint32 Index : Mesh->Triangles) { Values.Add(static_cast<uint16>(Index)); }
	Indices.IndexBufferRHI = UE::RHIResourceUtils::CreateIndexBufferFromArray(RHICmdList, TEXT("VoxelHorizonIndices"), Flags,
		TConstArrayView<uint16>(Values));
}

void FVoxelHorizonBuffers::BindBuffers()
{
	Data = FDataType{};
	Data.PositionComponent = FVertexStreamComponent(&Positions, 0, 12, VET_Float3);
	Data.PositionComponentSRV = Positions.ShaderResourceViewRHI;
	Data.TangentBasisComponents[0] = FVertexStreamComponent(&Tangents, 0, 8, VET_PackedNormal, EVertexStreamUsage::ManualFetch);
	Data.TangentBasisComponents[1] = FVertexStreamComponent(&Tangents, 4, 8, VET_PackedNormal, EVertexStreamUsage::ManualFetch);
	Data.TangentsSRV = Tangents.ShaderResourceViewRHI;
	Data.TextureCoordinates.Add(FVertexStreamComponent(&UVs, 0, 4, VET_Half2, EVertexStreamUsage::ManualFetch));
	Data.TextureCoordinatesSRV = UVs.ShaderResourceViewRHI;
	Data.NumTexCoords = 1;
	Data.LightMapCoordinateIndex = 0;
	Data.LightMapCoordinateComponent = Data.TextureCoordinates[0];
	Data.ColorComponent = FVertexStreamComponent(&Colors, 0, 4, VET_Color, EVertexStreamUsage::ManualFetch);
	Data.ColorComponentsSRV = Colors.ShaderResourceViewRHI;
	Data.ColorIndexMask = ~0u;
}

int64 FVoxelHorizonBuffers::RequestedBytes() const
{
	return int64(Positions.VertexBufferRHI->GetSize()) + Tangents.VertexBufferRHI->GetSize() + UVs.VertexBufferRHI->GetSize()
		+ Colors.VertexBufferRHI->GetSize() + Indices.IndexBufferRHI->GetSize();
}
