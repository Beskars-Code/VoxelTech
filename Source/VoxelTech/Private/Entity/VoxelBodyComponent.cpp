#include "Entity/VoxelBodyComponent.h"

#include "Entity/VoxelMotionComponent.h"
#include "GameFramework/Pawn.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelBody, Log, All);

namespace
{
	/** Created by Tools/assets/setup_editor_assets.py: the vertex colors, as sRGB. */
	const TCHAR* EntityMaterialPath = TEXT("/Game/Entities/M_VoxelEntity.M_VoxelEntity");
	/** How long a hit tints a creature red, in seconds (as in Minecraft). */
	constexpr float HurtSeconds = 0.4f;
}

UVoxelBodyComponent::UVoxelBodyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	// The body faces its own way (see FVoxelGameplayCore::Animate), not the actor's.
	SetUsingAbsoluteRotation(true);
}

void UVoxelBodyComponent::OnRegister()
{
	Super::OnRegister();
	if (!Animator)
	{
		Animator = MakeUnique<FVoxelAnimator>(Seed.Get(GetOwner()->GetUniqueID()));
	}
}

void UVoxelBodyComponent::SetSeed(uint32 InSeed)
{
	if (Seed != InSeed)
	{
		Seed = InSeed;
		Animator = MakeUnique<FVoxelAnimator>(InSeed);
	}
}

void UVoxelBodyComponent::Show(const FVoxelGameplayCore& Core, uint32 Entity, const TArray<FString>& WornItems)
{
	LoadMaterial();
	// New clothes keep the parts (and where the animation put them); new definitions may change them.
	if (&Core != ShownCore || Entity != ShownEntity || PartMeshes.Num() != Core.EntityInfo(Entity).PartCount)
	{
		RebuildParts(Core, Entity);
	}
	// Its number picks its own colors where a wearable varies them (each frog its own hue).
	const TArray<FVoxelPartMesh> Meshes = Core.MeshEntity(Entity, WornItems, Seed.Get(GetOwner()->GetUniqueID()));
	for (int32 Index = 0; Index < Meshes.Num() && Index < PartMeshes.Num(); ++Index)
	{
		const FVoxelPartMesh& Mesh = Meshes[Index];
		PartMeshes[Index]->CreateMeshSection(0, Mesh.Vertices, Mesh.Triangles, Mesh.Normals, {}, Mesh.Colors, {}, false);
		PartMeshes[Index]->SetMaterial(0, HurtMaterial ? HurtMaterial.Get() : Material.Get());
	}
	ShownCore = &Core;
	ShownEntity = Entity;
}

void UVoxelBodyComponent::LoadMaterial()
{
	if (Material)
	{
		return;
	}
	Material = LoadObject<UMaterialInterface>(nullptr, EntityMaterialPath);
	if (!Material)
	{
		UE_LOG(LogVoxelBody, Error, TEXT("Missing %s. Run Tools/assets/setup_editor_assets.py (see HOWTOSTART.md)."), EntityMaterialPath);
		Material = UMaterial::GetDefaultMaterial(MD_Surface);
	}
}

void UVoxelBodyComponent::RebuildParts(const FVoxelGameplayCore& Core, uint32 Entity)
{
	for (UProceduralMeshComponent* Mesh : PartMeshes)
	{
		Mesh->DestroyComponent();
	}
	PartMeshes.Reset();
	const int32 PartCount = Core.EntityInfo(Entity).PartCount;
	for (int32 Index = 0; Index < PartCount; ++Index)
	{
		PartMeshes.Add(MakePart(Core.Part(Entity, Index)));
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

void UVoxelBodyComponent::FlashHurt()
{
	LoadMaterial();
	if (!HurtMaterial)
	{
		HurtMaterial = UMaterialInstanceDynamic::Create(Material, this);
		for (UProceduralMeshComponent* Mesh : PartMeshes)
		{
			Mesh->SetMaterial(0, HurtMaterial);
		}
	}
	HurtLeft = HurtSeconds;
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
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!Core || Core != ShownCore || !Animator)
	{
		return;
	}
	const float BodyYaw = Core->Animate(*Animator, ShownEntity, DeltaTime, ObserveOwner(), Placements);
	// Tipping over, it rolls onto its side about the point between its feet, raised so its side rests on the ground.
	SetWorldRotation(FRotator(0.f, BodyYaw, 90.f * Tip));
	const float HalfWidth = Core->EntityInfo(ShownEntity).Width / 2.f;
	SetRelativeLocation(FVoxelMotion::ToUnreal(FVector(0.0, HalfWidth * Tip, 0.0)));
	if (HurtMaterial)
	{
		HurtLeft = FMath::Max(0.f, HurtLeft - DeltaTime);
		HurtMaterial->SetScalarParameterValue(TEXT("Hurt"), HurtLeft / HurtSeconds);
	}
	for (int32 Index = 0; Index < Placements.Num() && Index < PartMeshes.Num(); ++Index)
	{
		PartMeshes[Index]->SetRelativeTransform(Placements[Index]);
	}
}

FVoxelCreatureState UVoxelBodyComponent::ObserveOwner() const
{
	if (GivenState)
	{
		return *GivenState;
	}
	FVoxelCreatureState State;
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return State;
	}
	const UVoxelMotionComponent* Motion = Owner->FindComponentByClass<UVoxelMotionComponent>();
	State.Velocity = FVoxelMotion::FromUnreal(Owner->GetVelocity());
	State.bOnGround = !Motion || Motion->IsOnGround();
	State.bFlying = Motion && Motion->IsFlying();
	State.bSwinging = bSwinging;
	State.Actions = Actions;
	// Where it looks, not where the camera looks from: the front view's camera looks back at the player.
	const APawn* Pawn = Cast<APawn>(Owner);
	const FRotator Aim = Pawn && Pawn->GetController() ? Pawn->GetControlRotation() : Owner->GetActorRotation();
	State.LookYaw = Aim.Yaw;
	State.LookPitch = FRotator::NormalizeAxis(Aim.Pitch);
	return State;
}
