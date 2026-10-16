#include "Weather/Effects/VoxelRollingActor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "Weather/VoxelWeatherSubsystem.h"

namespace
{
	/** Share of the wind's speed it rolls at, and how quickly it picks that speed up. */
	constexpr float WindFollow = 0.3f;
	constexpr float Pickup = 1.2f;
	/** Ground this much higher than where it rolls is a wall, in centimeters. */
	constexpr double Wall = 120.0;
	constexpr float GrowSeconds = 0.6f;
	constexpr float ShrinkSeconds = 1.5f;
}

AVoxelRollingActor::AVoxelRollingActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Spin = CreateDefaultSubobject<USceneComponent>(TEXT("Spin"));
	Spin->SetupAttachment(RootComponent);
	Model = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Model"));
	Model->SetupAttachment(Spin);
	Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Model->bVisibleInRayTracing = false;
}

void AVoxelRollingActor::Start(UStaticMesh* Mesh, float InScale, float InLifetime)
{
	Model->SetStaticMesh(Mesh);
	Scale = InScale;
	Lifetime = InLifetime;
	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	// Turn around the model's middle, not its foot.
	Model->SetRelativeLocation(-Bounds.Origin);
	Radius = static_cast<float>(FMath::Max(Bounds.BoxExtent.Z, 10.0)) * Scale;
	HopHeight = Radius * FMath::FRandRange(0.4f, 0.9f);
	Ground = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GroundHeight(GetActorLocation()).Get(GetActorLocation().Z);
	Spin->SetRelativeScale3D(FVector(0.01));
	Tick(0.f);
}

void AVoxelRollingActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const FVoxelWeatherSample* Weather = GetWorld()->GetSubsystem<UVoxelWeatherSubsystem>()->GetLocal();
	const FVector2f Wind = Weather ? Weather->Wind : FVector2f::ZeroVector;
	const FVector Target(Wind.X * FVoxelWeatherCore::KmhToCms * WindFollow, Wind.Y * FVoxelWeatherCore::KmhToCms * WindFollow, 0.0);
	Velocity += (Target - Velocity) * FMath::Min(1.f, DeltaSeconds * Pickup);
	FVector Next = GetActorLocation() + Velocity * DeltaSeconds;
	const TOptional<double> Under = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GroundHeight(Next);
	if (!Under || Age >= Lifetime)
	{
		Destroy();
		return;
	}
	if (*Under > Ground + Wall)
	{
		// A wall: bounce back and lose speed.
		Velocity *= -0.35;
		Next = GetActorLocation();
	}
	else
	{
		Ground = FMath::Lerp(Ground, *Under, FMath::Min(1.f, DeltaSeconds * 8.f));
	}
	const float Moved = static_cast<float>(FVector::Dist2D(Next, GetActorLocation()));
	Travelled += Moved;
	const float Hop = FMath::Abs(FMath::Sin(Travelled / (Radius * 6.f))) * HopHeight;
	SetActorLocation(FVector(Next.X, Next.Y, Ground + Radius + Hop));
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, Velocity.GetSafeNormal2D());
	if (!Axis.IsNearlyZero())
	{
		Turned = FQuat(Axis.GetSafeNormal(), Moved / Radius) * Turned;
		Spin->SetRelativeRotation(Turned);
	}
	const float Grown = FMath::Min(1.f, Age / GrowSeconds) * FMath::Clamp((Lifetime - Age) / ShrinkSeconds, 0.f, 1.f);
	Spin->SetRelativeScale3D(FVector(FMath::Max(Grown * Scale, 0.01f)));
}
