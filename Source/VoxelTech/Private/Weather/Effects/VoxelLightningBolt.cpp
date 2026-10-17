#include "Weather/Effects/VoxelLightningBolt.h"

#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "VoxelLightningShape.h"
#include "Weather/VoxelWeatherSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelWeather, Log, All);

namespace
{
	/** Lines are this many times wider than their white-hot core, to hold the glow around it. */
	constexpr float Spread = 12.f;
	/** The core's narrowest width, and its share of the distance to the camera, so a far bolt still shows. */
	constexpr float NearestWidth = 60.f;
	constexpr float WidthPerDistance = 0.0006f;
	/** How bright the leader is, and how fast a return stroke fades from its peak (seconds to a third). */
	constexpr float LeaderLight = 0.2f;
	constexpr float StrokeFade = 0.05f;
	/** The channel glows this much between strokes, and fades over this many seconds after the last. */
	constexpr float ChannelGlow = 0.12f;
	constexpr float Afterglow = 0.4f;
	/** Later strokes follow the main channel and leave the forks this bright. */
	constexpr float LaterForkLight = 0.12f;
	/** The material's glow and the point light's intensity at full light. */
	constexpr float PeakGlow = 60.f;
	constexpr float PeakLight = 8.0e6f;
	/** The point light's height above the strike and how far it reaches, in centimeters. */
	constexpr float LightHeight = 6000.f;
	constexpr float LightReach = 160000.f;
	/** Lightning this far away (centimeters) barely lights the sky. */
	constexpr float FarFlash = 300000.f;
}

AVoxelLightningBolt::AVoxelLightningBolt()
{
	PrimaryActorTick.bCanEverTick = true;
	Bolt = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Bolt"));
	RootComponent = Bolt;
	Bolt->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Bolt->SetCastShadow(false);
	Bolt->bVisibleInRayTracing = false;
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Bolt);
	Light->SetCastShadows(false);
	Light->SetAttenuationRadius(LightReach);
	Light->SetRelativeLocation(FVector(0.f, 0.f, LightHeight));
	Light->Intensity = 0.f;
}

void AVoxelLightningBolt::Strike(uint64 Seed, const FLinearColor& Color, const FVector& Camera, float Late)
{
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Weather/M_VoxelLightning.M_VoxelLightning"));
	if (!Base)
	{
		UE_LOG(LogVoxelWeather, Error, TEXT("Lightning: /Game/Weather/M_VoxelLightning is missing; run Tools/assets/setup_weather_assets.py with the editor closed."));
		Destroy();
		return;
	}
	Material = UMaterialInstanceDynamic::Create(Base, this);
	Material->SetVectorParameterValue(TEXT("Color"), Color);
	Material->SetScalarParameterValue(TEXT("Spread"), Spread);
	FRandomStream Random(static_cast<int32>(Seed ^ (Seed >> 32)));
	const FVector Local = Camera - GetActorLocation();
	const float Distance = static_cast<float>(Local.Size());
	const FVoxelLightningShape Shape(Random, Local, FMath::Max(NearestWidth, Distance * WidthPerDistance), Spread);
	Bolt->CreateMeshSection(0, Shape.Vertices, Shape.Triangles, {}, Shape.Offsets, Shape.Looks, {}, false);
	Bolt->SetMaterial(0, Material);
	Light->SetLightColor(Color);
	FlashStrength = FMath::Clamp(1.f - Distance / FarFlash, 0.1f, 1.f);
	PlanStrokes(Random);
	FString Starts;
	for (const FVoxelLightningStroke& Stroke : Strokes) { Starts += FString::Printf(TEXT(" %.2f"), Stroke.Start); }
	UE_LOG(LogVoxelWeather, Log, TEXT("Lightning %.0f m away: %d vertices, leader %.2f s, strokes at%s s"), Distance / 100.f, Shape.Vertices.Num(), Leader, *Starts);
	// Seen late after a hitch, it picks up where every other player already is.
	Age = FMath::Max(Late, 0.f);
	Tick(0.f);
}

void AVoxelLightningBolt::PlanStrokes(FRandomStream& Random)
{
	Leader = Random.FRandRange(0.05f, 0.09f);
	float Start = Leader;
	const int32 Count = Random.RandRange(1, 4);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Strokes.Add({Start, Index == 0 ? 1.f : static_cast<float>(Random.FRandRange(0.45f, 0.85f))});
		Start += Random.FRandRange(0.05f, 0.12f);
	}
}

float AVoxelLightningBolt::LightAt(float Time) const
{
	if (Time < Leader) { return LeaderLight; }
	float Brightness = ChannelGlow * FMath::Clamp(1.f - (Time - Strokes.Last().Start) / Afterglow, 0.f, 1.f);
	for (const FVoxelLightningStroke& Stroke : Strokes)
	{
		if (Time >= Stroke.Start) { Brightness = FMath::Max(Brightness, Stroke.Peak * FMath::Exp((Stroke.Start - Time) / StrokeFade)); }
	}
	return Brightness;
}

void AVoxelLightningBolt::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	if (Age >= Strokes.Last().Start + Afterglow)
	{
		Destroy();
		return;
	}
	const float Brightness = LightAt(Age);
	ShowChannel(Brightness);
	// Only the return strokes light the ground and the sky.
	if (Age < Leader) { return; }
	Light->SetIntensity(PeakLight * Brightness);
	GetWorld()->GetSubsystem<UVoxelWeatherSubsystem>()->Flash(FlashStrength * Brightness);
}

void AVoxelLightningBolt::ShowChannel(float Brightness)
{
	Material->SetScalarParameterValue(TEXT("Glow"), PeakGlow * Brightness);
	// The leader grows down from the cloud; once it lands, every part shows.
	Material->SetScalarParameterValue(TEXT("Reach"), Age < Leader ? Age / Leader : 2.f);
	const bool bLaterStroke = Strokes.Num() > 1 && Age >= Strokes[1].Start;
	Material->SetScalarParameterValue(TEXT("ForkLight"), bLaterStroke ? LaterForkLight : 1.f);
}
