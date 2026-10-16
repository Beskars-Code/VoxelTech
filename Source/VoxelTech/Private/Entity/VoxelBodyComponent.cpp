#include "Entity/VoxelBodyComponent.h"

#include "GameFramework/Pawn.h"
#include "Materials/Material.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/VoxelTerrainCore.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelBody, Log, All);

namespace
{
	/** Created by Tools/setup_editor_assets.py: the vertex colors, as sRGB. */
	const TCHAR* EntityMaterialPath = TEXT("/Game/Entities/M_VoxelEntity.M_VoxelEntity");

	/** Walking at this speed (cm/s) or faster swings the limbs fully. */
	constexpr float FullSwingSpeed = 300.f;
	/** How quickly the swing eases in and out, per second. */
	constexpr float SwingEase = 8.f;
	/** The head looks no further up or down than this, in degrees. */
	constexpr float MostHeadTilt = 80.f;
}

UVoxelBodyComponent::UVoxelBodyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UVoxelBodyComponent::Show(const FVoxelGameplayCore& Core, uint32 Entity, const TArray<FString>& WornItems)
{
	if (!Material)
	{
		Material = LoadObject<UMaterialInterface>(nullptr, EntityMaterialPath);
		if (!Material)
		{
			UE_LOG(LogVoxelBody, Error, TEXT("Missing %s. Run Tools/setup_editor_assets.py (see HOWTOSTART.md)."), EntityMaterialPath);
			Material = UMaterial::GetDefaultMaterial(MD_Surface);
		}
	}
	const FVoxelEntityInfo Info = Core.EntityInfo(Entity);
	StrideLength = Info.Height * FVoxelTerrainCore::BlockSize * 0.9f;
	if (Parts.Num() != Info.PartCount)
	{
		for (UProceduralMeshComponent* Mesh : PartMeshes)
		{
			Mesh->DestroyComponent();
		}
		PartMeshes.Reset();
		Parts.Reset();
		for (int32 Index = 0; Index < Info.PartCount; ++Index)
		{
			Parts.Add(Core.Part(Entity, Index));
			PartMeshes.Add(MakePart(Parts.Last()));
		}
	}
	const TArray<FVoxelPartMesh> Meshes = Core.MeshEntity(Entity, WornItems);
	for (int32 Index = 0; Index < Meshes.Num() && Index < PartMeshes.Num(); ++Index)
	{
		const FVoxelPartMesh& Mesh = Meshes[Index];
		PartMeshes[Index]->CreateMeshSection(0, Mesh.Vertices, Mesh.Triangles, Mesh.Normals, {}, Mesh.Colors, {}, false);
		PartMeshes[Index]->SetMaterial(0, Material);
	}
}

UProceduralMeshComponent* UVoxelBodyComponent::MakePart(const FVoxelPartInfo& Info)
{
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(GetOwner(), MakeUniqueObjectName(GetOwner(), UProceduralMeshComponent::StaticClass(), Info.Name));
	Mesh->SetupAttachment(this);
	Mesh->SetRelativeLocation(Info.Pivot);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetOwnerNoSee(!bSeenByOwner);
	Mesh->RegisterComponent();
	return Mesh;
}

void UVoxelBodyComponent::SetSeenByOwner(bool bSeen)
{
	bSeenByOwner = bSeen;
	for (UProceduralMeshComponent* Mesh : PartMeshes)
	{
		Mesh->SetOwnerNoSee(!bSeen);
	}
}

void UVoxelBodyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const AActor* Owner = GetOwner();
	const float Speed = Owner ? Owner->GetVelocity().Size2D() : 0.f;
	Stride = FMath::Fmod(Stride + Speed * DeltaTime / StrideLength, 1.0);
	SwingAmount = FMath::FInterpTo(SwingAmount, FMath::Clamp(Speed / FullSwingSpeed, 0.f, 1.f), DeltaTime, SwingEase);
	const APawn* Pawn = Cast<APawn>(Owner);
	const float LookPitch = Pawn ? FMath::Clamp(FRotator::NormalizeAxis(Pawn->GetBaseAimRotation().Pitch), -MostHeadTilt, MostHeadTilt) : 0.f;
	for (int32 Index = 0; Index < Parts.Num(); ++Index)
	{
		const FVoxelPartInfo& Part = Parts[Index];
		float Pitch = 0.f;
		if (Part.Animation == EVoxelPartAnimation::Swing)
		{
			Pitch = Part.SwingAngle * SwingAmount * FMath::Sin(UE_TWO_PI * (Stride + Part.SwingPhase));
		}
		else if (Part.Animation == EVoxelPartAnimation::Look)
		{
			Pitch = LookPitch;
		}
		// A positive pitch swings a hanging limb forward and tips the head up.
		PartMeshes[Index]->SetRelativeRotation(FRotator(Pitch, 0.f, 0.f));
	}
}
