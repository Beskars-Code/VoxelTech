#include "Terrain/VoxelPlantMesh.h"

#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Terrain/VoxelTerrainCore.h"

namespace
{
	const FName PlantSlot(TEXT("Plant"));
}

UStaticMesh* MakeVoxelPlantMesh(const FVoxelSectionMesh& Mesh, UMaterialInterface* Material, UObject* Outer)
{
	FMeshDescription Description;
	FStaticMeshAttributes Attributes(Description);
	Attributes.Register();
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	// How each voxel takes light: its surface's roughness and specular (crates/mesher), which the plant materials read.
	TVertexInstanceAttributesRef<FVector2f> Surfaces = Attributes.GetVertexInstanceUVs();
	Surfaces.SetNumChannels(1);
	const FPolygonGroupID Group = Description.CreatePolygonGroup();
	Attributes.GetPolygonGroupMaterialSlotNames()[Group] = PlantSlot;

	TArray<FVertexInstanceID> Corners;
	Corners.Reserve(Mesh.Vertices.Num());
	for (int32 Index = 0; Index < Mesh.Vertices.Num(); ++Index)
	{
		const FVertexID Vertex = Description.CreateVertex();
		Positions[Vertex] = FVector3f(Mesh.Vertices[Index]);
		const FVertexInstanceID Corner = Description.CreateVertexInstance(Vertex);
		Normals[Corner] = FVector3f(Mesh.Normals[Index]);
		// The build stores vertex colors back as sRGB bytes, so this round-trips to the voxel's own
		// bytes, and the material turns them to linear, like creature parts.
		const FColor Color = Mesh.Colors.IsValidIndex(Index) ? Mesh.Colors[Index] : FColor::White;
		Colors[Corner] = FVector4f(FLinearColor(Color));
		Surfaces.Set(Corner, 0, Mesh.UV0.IsValidIndex(Index) ? FVector2f(Mesh.UV0[Index]) : FVector2f(0.9f, 0.35f));
		Corners.Add(Corner);
	}
	for (int32 Index = 0; Index + 2 < Mesh.Triangles.Num(); Index += 3)
	{
		Description.CreateTriangle(Group, {Corners[Mesh.Triangles[Index]], Corners[Mesh.Triangles[Index + 1]], Corners[Mesh.Triangles[Index + 2]]});
	}

	UStaticMesh* Plant = NewObject<UStaticMesh>(Outer);
	Plant->GetStaticMaterials().Add(FStaticMaterial(Material, PlantSlot, PlantSlot));
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bFastBuild = true;
	Plant->BuildFromMeshDescriptions({&Description}, Params);
	return Plant;
}
