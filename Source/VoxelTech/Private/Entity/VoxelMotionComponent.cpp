#include "Entity/VoxelMotionComponent.h"

#include "Engine/World.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Terrain/VoxelTerrainSubsystem.h"

namespace
{
	/** After a long hitch, simulate at most this much at once instead of freezing to catch up. */
	constexpr double MostCatchUpSeconds = 0.25;
}

UVoxelMotionComponent::UVoxelMotionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UVoxelMotionComponent::SetEntity(uint32 InEntity)
{
	Entity = InEntity;
}

void UVoxelMotionComponent::PlaceAt(const FVector& Location)
{
	Current = FVoxelMotion();
	Current.Position = FVoxelMotion::FromUnreal(Location);
	Previous = Current;
	Pending = 0.0;
	bPlaced = true;
	if (UpdatedComponent)
	{
		UpdatedComponent->SetWorldLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void UVoxelMotionComponent::HoldAt(const FVector& Location)
{
	bPlaced = false;
	Velocity = FVector::ZeroVector;
	if (UpdatedComponent)
	{
		UpdatedComponent->SetWorldLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void UVoxelMotionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	InputSinceStep += ConsumeInputVector();
	if (!bPlaced || !Entity || !Core || !Terrain || !UpdatedComponent || ShouldSkipUpdate(DeltaTime))
	{
		return;
	}
	const FString WorldType = Terrain->GetWorldType();
	if (WorldType.IsEmpty())
	{
		return;
	}
	// Unreal's X and Y are the server's x (east) and z (south).
	const FVector Held = InputSinceStep.GetClampedToMaxSize(1.0);
	FVoxelMoveInput Input;
	Input.Direction = FVector2D(Held.X, Held.Y);
	Input.bJump = bJumpHeld;
	Input.bSprint = bSprinting;
	Input.bFly = bFlying;
	Input.Rise = Rise;
	Input.Speed = Speed;
	const auto BlockAt = [Terrain](const FIntVector& Block) { return Terrain->BlockAt(Block); };
	Pending = FMath::Min(Pending + DeltaTime, MostCatchUpSeconds);
	while (Pending >= FVoxelGameplayCore::StepSeconds)
	{
		Previous = Current;
		Current = Core->Step(*Entity, WorldType, Current, Input, BlockAt);
		Pending -= FVoxelGameplayCore::StepSeconds;
		InputSinceStep = FVector::ZeroVector;
	}
	const FVector Drawn = FMath::Lerp(Previous.Position, Current.Position, Pending / FVoxelGameplayCore::StepSeconds);
	UpdatedComponent->SetWorldLocation(FVoxelMotion::ToUnreal(Drawn));
	Velocity = FVoxelMotion::ToUnreal(Current.Velocity);
	UpdateComponentVelocity();
}
