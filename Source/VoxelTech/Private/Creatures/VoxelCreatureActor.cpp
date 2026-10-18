#include "Creatures/VoxelCreatureActor.h"

#include "Components/SceneComponent.h"
#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Entity/VoxelBodyComponent.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "ModuleBindings/Tables/PlayerLocationTable.g.h"

namespace
{
	/** How quickly the jump between an old route and a new one fades, per second. */
	constexpr double CorrectionFade = 10.0;
	/** A gap wider than this (blocks) between routes is a real move: it jumps there. */
	constexpr double LargestCorrection = 2.0;
	/** One bite's swing, and tipping over when it dies, in seconds. */
	constexpr float BiteSeconds = 0.3f;
	constexpr float TipSeconds = 0.35f;
	/** Faster than this across (blocks per second), it looks where it goes. */
	constexpr double Moving = 0.2;
	/** Where a watched player's eyes are, above their feet in blocks. */
	constexpr double PlayerEyes = 1.5;

	/** Seconds since the Unix epoch, as the server's timestamps count them. */
	double UtcSeconds()
	{
		return (FDateTime::UtcNow() - FDateTime(1970, 1, 1)).GetTotalSeconds();
	}

	EVoxelGait GaitOf(ERouteGaitType Gait)
	{
		switch (Gait)
		{
		case ERouteGaitType::Hop:
			return EVoxelGait::Hop;
		case ERouteGaitType::Fly:
			return EVoxelGait::Fly;
		default:
			return EVoxelGait::Walk;
		}
	}
}

AVoxelCreatureActor::AVoxelCreatureActor()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Feet"));
	Body = CreateDefaultSubobject<UVoxelBodyComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
}

void AVoxelCreatureActor::Show(const FVoxelGameplayCore& Core, uint32 InEntity, const TArray<FString>& Look, uint32 Seed)
{
	Entity = InEntity;
	Body->SetSeed(Seed);
	Body->Show(Core, Entity, Look);
	ShownCore = &Core;
}

void AVoxelCreatureActor::Follow(const FCreatureRouteType& NewRow, const FString& InWorldType)
{
	if (bHasRoute && NewRow == Row)
	{
		return;
	}
	if (bHasRoute && NewRow.Hurts != Row.Hurts)
	{
		Body->FlashHurt();
	}
	if (bHasRoute && NewRow.Bites != Row.Bites)
	{
		BiteLeft = BiteSeconds;
	}
	bRestarted = !bHasRoute || !(NewRow.Started == Row.Started);
	CreatureId = NewRow.CreatureId;
	WorldType = InWorldType;
	Row = NewRow;
	Route.Gait = GaitOf(Row.Gait);
	Route.Speed = Row.Speed;
	Route.Rest = Row.Rest;
	Route.bLands = Row.Lands;
	Route.Points.Reset(Row.Points.Num());
	for (const FRoutePointType& Point : Row.Points)
	{
		Route.Points.Add(FVector(Point.X, Point.Y, Point.Z));
	}
	bHasRoute = true;
}

void AVoxelCreatureActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!bHasRoute || !Core || Core != ShownCore)
	{
		return;
	}
	const double Seconds = UtcSeconds() - Row.Started.GetMicroseconds() / 1e6;
	const FVoxelRouteSample Sample = Core->SampleRoute(Entity, WorldType, Route, Seconds);
	if (bRestarted)
	{
		// The new route starts where the server worked out the old one had it: the same spot, give or take the clocks.
		Correction = bDrawn ? Drawn - Sample.Position : FVector::ZeroVector;
		if (Correction.Size() > LargestCorrection)
		{
			Correction = FVector::ZeroVector;
		}
		bRestarted = false;
	}
	Correction *= FMath::Exp(-CorrectionFade * DeltaSeconds);
	Drawn = Sample.Position + Correction;
	bDrawn = true;
	SetActorLocation(FVoxelMotion::ToUnreal(Drawn));
	BiteLeft = FMath::Max(0.f, BiteLeft - DeltaSeconds);
	DeadFor = Row.Dying ? DeadFor + DeltaSeconds : 0.f;
	Body->SetTip(DeadFor / TipSeconds);
	Body->SetState(Observe(*Core, Sample));
}

FVoxelCreatureState AVoxelCreatureActor::Observe(const FVoxelGameplayCore& Core, const FVoxelRouteSample& Sample) const
{
	FVoxelCreatureState State;
	State.Velocity = Row.Dying ? FVector::ZeroVector : Sample.Velocity;
	State.bOnGround = Sample.bOnGround || Row.Dying;
	State.bFlying = Sample.bFlying && !Row.Dying;
	State.bSwinging = BiteLeft > 0.f;
	State.Actions = Sample.bArrived && !Row.Dying ? Row.Actions : 0;
	// It looks where it goes; standing, at the player it watches, or the way its route ended.
	State.LookYaw = Row.Yaw;
	const FVector2D Across(Sample.Velocity.X, Sample.Velocity.Z);
	if (Across.Size() > Moving)
	{
		State.LookYaw = FMath::RadiansToDegrees(FMath::Atan2(Across.Y, Across.X));
		return State;
	}
	if (!Row.Watching.IsSet())
	{
		return State;
	}
	const UVoxelConnectionSubsystem* Connection = GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	UDbConnection* Db = Connection ? Connection->GetConnection() : nullptr;
	if (!Db)
	{
		return State;
	}
	const FPlayerLocationType Watched = Db->Db->PlayerLocation->Identity->Find(Row.Watching.Value);
	if (!(Watched.Identity == Row.Watching.Value))
	{
		return State;
	}
	const FVector Eyes = Drawn + FVector(0.0, Core.EntityInfo(Entity).EyeHeight, 0.0);
	const FVector Toward = FVector(Watched.X, Watched.Y + PlayerEyes, Watched.Z) - Eyes;
	State.LookYaw = FMath::RadiansToDegrees(FMath::Atan2(Toward.Z, Toward.X));
	State.LookPitch = FMath::RadiansToDegrees(FMath::Atan2(Toward.Y, FVector2D(Toward.X, Toward.Z).Size()));
	return State;
}

FBox AVoxelCreatureActor::GetHitbox() const
{
	if (!ShownCore || !bDrawn)
	{
		return FBox(ForceInit);
	}
	const FVoxelEntityInfo Info = ShownCore->EntityInfo(Entity);
	const double Half = Info.Width / 2.0;
	const FVector Low = FVoxelMotion::ToUnreal(Drawn - FVector(Half, 0.0, Half));
	const FVector High = FVoxelMotion::ToUnreal(Drawn + FVector(Half, Info.Height, Half));
	return FBox(Low.ComponentMin(High), Low.ComponentMax(High));
}
