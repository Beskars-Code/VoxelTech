#include "Weather/Components/VoxelPrecipitationComponent.h"

#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	/** Quads in the mesh: the most one kind can show. */
	constexpr int32 Quads = 16000;
	/** The box around the camera particles fill, in centimeters. */
	const FVector3d Box(3600.0, 3600.0, 2200.0);

	double Wrap(double Value, double Size) { return Value - Size * FMath::FloorToDouble(Value / Size); }
	double Frac(double Value) { return Value - FMath::FloorToDouble(Value); }
}

UVoxelPrecipitationComponent::UVoxelPrecipitationComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCastShadow(false);
	bVisibleInRayTracing = false;
	bAffectDistanceFieldLighting = false;
	bAffectDynamicIndirectLighting = false;
	// Every quad starts on the component (on the camera); the vertex shader spreads them through the box.
	SetBoundsScale(200000.f);
}

void UVoxelPrecipitationComponent::Setup(const FVoxelPrecipitationLook& InLook, UMaterialInterface* BaseMaterial)
{
	Look = InLook;
	FullCount = Look.Density * static_cast<float>(Box.X * Box.Y * Box.Z / 1.0e6);
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector2D> Corners;
	TArray<FVector2D> SeedsA;
	TArray<FVector2D> SeedsB;
	Vertices.Reserve(Quads * 4);
	Triangles.Reserve(Quads * 6);
	FRandomStream Random(0x5eed);
	const FVector2D CornerUV[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
	for (int32 Quad = 0; Quad < Quads; ++Quad)
	{
		const FVector2D A(Random.FRand(), Random.FRand());
		const FVector2D B(Random.FRand(), Random.FRand());
		const int32 First = Vertices.Num();
		for (const FVector2D& Corner : CornerUV)
		{
			// A centimeter-wide quad, so the mesh keeps real triangles; the shader sets the size.
			Vertices.Add(FVector(Corner.X - 0.5, 0.0, Corner.Y - 0.5));
			Corners.Add(Corner);
			SeedsA.Add(A);
			SeedsB.Add(B);
		}
		Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3});
	}
	CreateMeshSection(0, Vertices, Triangles, {}, Corners, SeedsA, SeedsB, {}, {}, {}, false);
	Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	Material->SetVectorParameterValue(TEXT("Box"), FLinearColor(Box.X, Box.Y, Box.Z, 0.0));
	Material->SetScalarParameterValue(TEXT("Width"), Look.Width);
	Material->SetScalarParameterValue(TEXT("Length"), Look.Length);
	Material->SetScalarParameterValue(TEXT("Flutter"), Look.Flutter);
	Material->SetScalarParameterValue(TEXT("Opacity"), Look.Opacity);
	Material->SetVectorParameterValue(TEXT("Color"), Look.Color);
	SetMaterial(0, Material);
	SetVisibility(false);
}

void UVoxelPrecipitationComponent::Show(float Amount, const FVector2f& Wind, const FVector& Camera, float Brightness, UTexture* Shelter, const FVector4f& ShelterArea)
{
	const double Now = FPlatformTime::Seconds();
	const double Delta = LastShown < 0.0 ? 0.0 : FMath::Min(Now - LastShown, 0.25);
	LastShown = Now;
	const float Shown = FMath::Clamp(Amount * FullCount / Quads, 0.f, 1.f);
	SetVisibility(Shown > 0.0005f);
	if (!IsVisible() || !Material) { return; }
	const FVector3d Velocity(Wind.X * FVoxelWeatherCore::KmhToCms * Look.WindFollow, Wind.Y * FVoxelWeatherCore::KmhToCms * Look.WindFollow, -Look.FallSpeed);
	Drift = FVector3d(Wrap(Drift.X + Velocity.X * Delta, Box.X), Wrap(Drift.Y + Velocity.Y * Delta, Box.Y), Wrap(Drift.Z + Velocity.Z * Delta, Box.Z));
	const FLinearColor Phase(Frac((Drift.X - Camera.X) / Box.X), Frac((Drift.Y - Camera.Y) / Box.Y), Frac((Drift.Z - Camera.Z) / Box.Z), 0.f);
	Material->SetVectorParameterValue(TEXT("Phase"), Phase);
	Material->SetVectorParameterValue(TEXT("Velocity"), FLinearColor(Velocity.X, Velocity.Y, Velocity.Z, 0.0));
	Material->SetScalarParameterValue(TEXT("Amount"), Shown);
	Material->SetScalarParameterValue(TEXT("Brightness"), Brightness);
	Material->SetScalarParameterValue(TEXT("CameraZ"), Camera.Z);
	Material->SetTextureParameterValue(TEXT("Shelter"), Shelter);
	Material->SetVectorParameterValue(TEXT("ShelterArea"), FLinearColor(ShelterArea.X, ShelterArea.Y, ShelterArea.Z, 0.f));
}
