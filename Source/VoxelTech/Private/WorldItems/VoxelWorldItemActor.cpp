#include "WorldItems/VoxelWorldItemActor.h"

#include "Components/SceneComponent.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "ProceduralMeshComponent.h"

namespace
{
	/** Degrees turned per second, and how high (centimeters) and how fast (radians per second) it bobs above the ground. */
	constexpr float TurnSpeed = 60.f;
	constexpr float BobLift = 10.f;
	constexpr float BobHeight = 6.f;
	constexpr float BobSpeed = 2.f;
	/** How far apart the copies of a stack lie, in centimeters. */
	const FVector CopyOffset(7.f, 5.f, 4.f);
}

AVoxelWorldItemActor::AVoxelWorldItemActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Rest"));
	Spin = CreateDefaultSubobject<USceneComponent>(TEXT("Spin"));
	Spin->SetupAttachment(RootComponent);
}

void AVoxelWorldItemActor::Show(const FVoxelPartMesh& Model, UMaterialInterface* Material, int32 Copies, float Phase)
{
	for (UProceduralMeshComponent* Mesh : Meshes)
	{
		Mesh->DestroyComponent();
	}
	Meshes.Reset();
	Age = Phase;
	for (int32 Copy = 0; Copy < Copies; ++Copy)
	{
		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this);
		Mesh->SetupAttachment(Spin);
		Mesh->SetRelativeLocation(CopyOffset * (Copy - (Copies - 1) / 2.f));
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->CreateMeshSection(0, Model.Vertices, Model.Triangles, Model.Normals, {}, Model.Colors, {}, false);
		Mesh->SetMaterial(0, Material);
		Mesh->RegisterComponent();
		Meshes.Add(Mesh);
	}
}

void AVoxelWorldItemActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float Bob = BobLift + BobHeight * FMath::Sin(Age * BobSpeed);
	Spin->SetRelativeLocationAndRotation(FVector(0.f, 0.f, Bob), FRotator(0.f, FMath::Fmod(Age * TurnSpeed, 360.f), 0.f));
}
