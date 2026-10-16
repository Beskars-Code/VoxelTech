#include "Effects/VoxelEffectsActor.h"

#include "Effects/VoxelEffectsCore.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "voxeltech_bridge.h"

namespace
{
	/** The particle texture holds this many particles per row, three texels each (M_VoxelEffect reads it the same way). */
	constexpr int32 ParticlesPerRow = 64;
	constexpr int32 TexelsPerParticle = 3;
	constexpr int32 TextureWidth = ParticlesPerRow * TexelsPerParticle;
	/** Each shape owns this many rows of the texture. */
	constexpr int32 RowsPerShape = AVoxelEffectsActor::MostPerShape / ParticlesPerRow;
	constexpr int32 BytesPerTexel = 16;
	constexpr int32 BytesPerRow = TextureWidth * BytesPerTexel;
	/** A batch's first size, in copies of its shape. */
	constexpr int32 FirstCopies = 16;
	/** The batches' bounds are their meshes' few-centimeter boxes scaled this much, so they cover where particles
	 *  drift around the camera. */
	constexpr float BoundsScale = 2000.f;

	static_assert(AVoxelEffectsActor::MostPerShape == VT_EFFECTS_MOST_PER_SHAPE, "the actor draws as many particles as the effects keep");
	static_assert(AVoxelEffectsActor::MostShapes * RowsPerShape <= 2048, "every texture row stays exact in the mesh's 16-bit UVs");
}

AVoxelEffectsActor::AVoxelEffectsActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Particles"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->bAffectDistanceFieldLighting = false;
	Mesh->SetVisibleInRayTracing(false);
	Mesh->SetReceivesDecals(false);
	Mesh->SetMobility(EComponentMobility::Movable);
}

void AVoxelEffectsActor::Setup(UMaterialInterface* Solid, UMaterialInterface* SeeThrough, TArray<FVoxelEffectShape> InShapes)
{
	Shapes = MoveTemp(InShapes);
	Data.SetNumZeroed(Shapes.Num() * MostPerShape * FVoxelEffectsCore::FloatsPerParticle);
	// Starts all zeros (every particle size 0), so rows never written draw nothing.
	const TConstArrayView64<uint8> Zeros(reinterpret_cast<const uint8*>(Data.GetData()), Data.Num() * sizeof(float));
	Particles = UTexture2D::CreateTransient(TextureWidth, Shapes.Num() * RowsPerShape, PF_A32B32G32R32F, TEXT("VoxelEffectParticles"), Zeros);
	Particles->Filter = TF_Nearest;
	Particles->SRGB = false;
	Particles->NeverStream = true;
	Particles->UpdateResource();
	SolidMaterial = UMaterialInstanceDynamic::Create(Solid, this);
	SolidMaterial->SetTextureParameterValue(TEXT("Particles"), Particles);
	SeeThroughMaterial = UMaterialInstanceDynamic::Create(SeeThrough, this);
	SeeThroughMaterial->SetTextureParameterValue(TEXT("Particles"), Particles);
	Copies.Init(0, Shapes.Num());
	Shown.Init(0, Shapes.Num());
	for (int32 Shape = 0; Shape < Shapes.Num(); ++Shape)
	{
		BuildBatch(Shape, FirstCopies);
	}
	// The batches all sit at the actor until the material moves their copies: bounds wide enough for where they go.
	Mesh->SetBoundsScale(BoundsScale);
}

void AVoxelEffectsActor::BuildBatch(int32 Shape, int32 InCopies)
{
	const FVoxelSectionMesh& Source = Shapes[Shape].Mesh;
	FVoxelSectionMesh Batch;
	for (int32 Copy = 0; Copy < InCopies; ++Copy)
	{
		// UV0 holds the copy's particle: its column and row in the texture, small whole numbers that the mesh's
		// 16-bit UVs keep exactly.
		const FVector2D Cell(Copy % ParticlesPerRow, Shape * RowsPerShape + Copy / ParticlesPerRow);
		const int32 First = Batch.Vertices.Num();
		Batch.Vertices.Append(Source.Vertices);
		Batch.Normals.Append(Source.Normals);
		Batch.Colors.Append(Source.Colors);
		Batch.UV0.SetNum(Batch.Vertices.Num());
		for (int32 Vertex = First; Vertex < Batch.Vertices.Num(); ++Vertex) { Batch.UV0[Vertex] = Cell; }
		for (const int32 Index : Source.Triangles) { Batch.Triangles.Add(First + Index); }
	}
	Mesh->CreateMeshSection(Shape, Batch.Vertices, Batch.Triangles, Batch.Normals, Batch.UV0, Batch.Colors, {}, false);
	Mesh->SetMaterial(Shape, Shapes[Shape].bSeeThrough ? SeeThroughMaterial.Get() : SolidMaterial.Get());
	Mesh->SetMeshSectionVisible(Shape, Shown[Shape] > 0);
	Copies[Shape] = InCopies;
}

FVector AVoxelEffectsActor::Follow(const FVector& Camera)
{
	const FVector Block = (Camera / 100.0).GridSnap(1.0) * 100.0;
	if (!Block.Equals(GetActorLocation())) { SetActorLocation(Block); }
	return Block;
}

void AVoxelEffectsActor::Show(const TArray<uint32>& Counts)
{
	TArray<int32> Rows;
	Rows.Init(0, Shapes.Num());
	for (int32 Shape = 0; Shape < Shapes.Num(); ++Shape)
	{
		Rows[Shape] = PrepareShape(Shape, FMath::Min(static_cast<int32>(Counts[Shape]), MostPerShape));
	}
	Upload(Rows);
}

int32 AVoxelEffectsActor::PrepareShape(int32 Shape, int32 Count)
{
	if (Count > Copies[Shape])
	{
		BuildBatch(Shape, FMath::Min(static_cast<int32>(FMath::RoundUpToPowerOfTwo(Count)), MostPerShape));
	}
	const int32 Last = FMath::Max(Count, Shown[Shape]);
	if ((Count > 0) != (Shown[Shape] > 0)) { Mesh->SetMeshSectionVisible(Shape, Count > 0); }
	Shown[Shape] = Count;
	// Particles that died since last frame get size 0, which collapses their copies.
	const int32 First = Shape * MostPerShape;
	constexpr int32 Floats = FVoxelEffectsCore::FloatsPerParticle;
	FMemory::Memzero(Data.GetData() + (First + Count) * Floats, (Last - Count) * Floats * sizeof(float));
	return FMath::DivideAndRoundUp(Last, ParticlesPerRow);
}

void AVoxelEffectsActor::Upload(const TArray<int32>& Rows)
{
	int32 TotalRows = 0;
	for (const int32 ShapeRows : Rows) { TotalRows += ShapeRows; }
	if (TotalRows == 0) { return; }
	// The rows in use, one shape after another, and where each shape's go in the texture.
	uint8* Packed = static_cast<uint8*>(FMemory::Malloc(TotalRows * BytesPerRow));
	FUpdateTextureRegion2D* Regions = new FUpdateTextureRegion2D[Shapes.Num()];
	int32 Used = 0, Next = 0;
	for (int32 Shape = 0; Shape < Shapes.Num(); ++Shape)
	{
		if (Rows[Shape] == 0) { continue; }
		const uint8* From = reinterpret_cast<const uint8*>(Data.GetData()) + Shape * RowsPerShape * BytesPerRow;
		FMemory::Memcpy(Packed + Next * BytesPerRow, From, Rows[Shape] * BytesPerRow);
		Regions[Used++] = FUpdateTextureRegion2D(0, Shape * RowsPerShape, 0, Next, TextureWidth, Rows[Shape]);
		Next += Rows[Shape];
	}
	Particles->UpdateTextureRegions(0, Used, Regions, BytesPerRow, BytesPerTexel, Packed,
		[](uint8* SourceData, const FUpdateTextureRegion2D* InRegions)
		{
			FMemory::Free(SourceData);
			delete[] InRegions;
		});
}
