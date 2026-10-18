#include "WorldItems/VoxelWorldItemModel.h"

namespace
{
	/** The icon's side in pixels, and the model's width in centimeters: half a block. */
	constexpr int32 Pixels = 16;
	constexpr double ModelWidth = 50.0;
	constexpr uint8 OpaqueAlpha = 128;

	bool IsOpaque(const TArray<uint8>& Rgba, int32 Column, int32 Row)
	{
		const bool bInside = Column >= 0 && Column < Pixels && Row >= 0 && Row < Pixels;
		return bInside && Rgba[(Row * Pixels + Column) * 4 + 3] >= OpaqueAlpha;
	}

	/** Adds a quad facing Normal from its corners in order around it. Unreal draws a triangle's front where
	 *  (B - A) x (C - A) points away from the viewer, so the winding follows the normal. */
	void AddQuad(FVoxelPartMesh& Mesh, const FVector (&Corners)[4], const FVector& Normal, const FColor& Color)
	{
		const int32 First = Mesh.Vertices.Num();
		for (const FVector& Corner : Corners)
		{
			Mesh.Vertices.Add(Corner);
			Mesh.Normals.Add(Normal);
			Mesh.Colors.Add(Color);
		}
		const bool bTowardNormal = FVector::DotProduct(FVector::CrossProduct(Corners[1] - Corners[0], Corners[2] - Corners[0]), Normal) > 0.0;
		static constexpr int32 Facing[6] = {0, 2, 1, 0, 3, 2};
		static constexpr int32 Reversed[6] = {0, 1, 2, 0, 2, 3};
		for (const int32 Corner : bTowardNormal ? Facing : Reversed)
		{
			Mesh.Triangles.Add(First + Corner);
		}
	}

	/** Adds the side of Box facing Sign (1 or -1) along Axis (0 X, 1 Y, 2 Z). */
	void AddFace(FVoxelPartMesh& Mesh, const FBox& Box, int32 Axis, double Sign, const FColor& Color)
	{
		const int32 U = (Axis + 1) % 3;
		const int32 V = (Axis + 2) % 3;
		const double Us[4] = {Box.Min[U], Box.Max[U], Box.Max[U], Box.Min[U]};
		const double Vs[4] = {Box.Min[V], Box.Min[V], Box.Max[V], Box.Max[V]};
		FVector Corners[4];
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Corners[Index] = Sign > 0.0 ? Box.Max : Box.Min;
			Corners[Index][U] = Us[Index];
			Corners[Index][V] = Vs[Index];
		}
		FVector Normal = FVector::ZeroVector;
		Normal[Axis] = Sign;
		AddQuad(Mesh, Corners, Normal, Color);
	}

	/** Adds one opaque pixel as a cube: its front and back, and each edge no opaque neighbor covers. The picture
	 *  stands in the X-Z plane, rows from the top, one pixel deep along Y. */
	void AddPixel(FVoxelPartMesh& Mesh, const TArray<uint8>& Rgba, int32 Column, int32 Row)
	{
		const uint8* Pixel = &Rgba[(Row * Pixels + Column) * 4];
		const FColor Color(Pixel[0], Pixel[1], Pixel[2], 255);
		const double Size = ModelWidth / Pixels;
		const FVector Min((Column - Pixels / 2) * Size, -Size / 2.0, (Pixels - 1 - Row) * Size);
		const FBox Box(Min, Min + FVector(Size));
		AddFace(Mesh, Box, 1, -1.0, Color);
		AddFace(Mesh, Box, 1, 1.0, Color);
		static const FIntPoint Steps[4] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
		for (const FIntPoint& Step : Steps)
		{
			if (!IsOpaque(Rgba, Column + Step.X, Row + Step.Y))
			{
				const bool bAlongX = Step.X != 0;
				AddFace(Mesh, Box, bAlongX ? 0 : 2, bAlongX ? Step.X : -Step.Y, Color);
			}
		}
	}
}

FVoxelPartMesh BuildWorldItemModel(const FVoxelGameplayCore& Core, const FString& Item)
{
	const TArray<uint8> Rgba = Core.DrawItemIcon(Item, Pixels, 0, 1);
	FVoxelPartMesh Mesh;
	for (int32 Row = 0; Row < Pixels; ++Row)
	{
		for (int32 Column = 0; Column < Pixels; ++Column)
		{
			if (IsOpaque(Rgba, Column, Row))
			{
				AddPixel(Mesh, Rgba, Column, Row);
			}
		}
	}
	return Mesh;
}
