#include "Sky/VoxelSkyActor.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Rendering/SkyAtmosphereCommonData.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sky/VoxelMoonComponent.h"
#include "Sky/VoxelSkyCore.h"
#include "Sky/VoxelStarsComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelSky, Log, All);

namespace
{
	/** The Milky Way dome mesh has radius 100; this puts it 400,000 km out, as CelestialVault does. */
	constexpr double VaultScale = 4.0e8;
	/** A full moon's light as a share of the sun's, and its color temperature (a little blue). */
	constexpr float FullMoonShare = 0.02f;
	constexpr float MoonTemperature = 7800.f;
	/** In a full storm: the sun and moon's share of their light, and the sky light's. */
	constexpr float StormLight = 0.06f;
	constexpr float StormSkyLight = 0.5f;
	/** Exposure (in stops) and color saturation in a full storm, so storms look dark despite auto-exposure. */
	constexpr float DarkestExposure = -1.8f;
	constexpr float DullestSaturation = 0.7f;
	/** Exposure on the darkest night (stops) and its color saturation, so night stays night instead of being brightened back to day. */
	TAutoConsoleVariable<float> NightExposure(TEXT("voxel.Sky.NightExposure"), -2.f,
		TEXT("Exposure change in stops on the darkest night, so auto-exposure does not brighten night back to day."));
	constexpr float NightSaturation = 0.75f;
	/** The faint light from high above on any night (starlight and the night sky's glow), as a share of the sun's, so a moonless night is dark but readable. */
	TAutoConsoleVariable<float> NightLightShare(TEXT("voxel.Sky.NightLight"), 0.012f,
		TEXT("Light from high above at night, as a share of the sun's (a full moon adds 0.02), so a moonless night stays readable."));
	/** The sky light at night, times its own brightness: night light comes from the whole sky, so it reaches the sides
	 *  and undersides of things, not only their tops. Lumen keeps it out of caves. */
	TAutoConsoleVariable<float> NightSkyLight(TEXT("voxel.Sky.NightSkyLight"), 4.f,
		TEXT("The sky light's brightness at night, times its day brightness, so the sides of things are not black at night."));
	/** At a full lightning flash: the exposure added (in stops) and the sky light's extra brightness (times its own). */
	constexpr float FlashExposure = 1.5f;
	constexpr float FlashSkyLight = 6.f;
	/** The sun casts shadows until it is this far below the horizon (sine of its height); then the night's light does,
	 *  growing to full by NightFull. Only one of them lights the land, so no unshadowed light reaches caves. */
	constexpr float SunsetShadows = -0.02f;
	constexpr float NightFull = -0.1f;
	/** How wide the night's light is (degrees) when it comes only from high above, so a moonless night casts soft
	 *  shadows instead of a noon sun's; the moon's own light is as wide as the moon. */
	constexpr float NightSkyAngle = 40.f;
	/** The smallest change of the night light's width (degrees) worth applying: each change rebuilds the light. */
	constexpr float AngleStep = 1.f;
	/** The sun's height (sine) where dusk ends and where full daylight begins. */
	constexpr float DuskEnd = -0.1f;
	constexpr float DayStart = 0.15f;
	/** The sun's color through the air is read as if it stood at least this high (sine, about 1 degree), so it stays
	 *  a sunset's red while its light fades below the horizon instead of turning black. */
	constexpr double LowestTintHeight = 0.02;

	/** How far the night's light has taken over from the sun's, from 0 while the sun casts shadows to 1. */
	float SunDown(const FVoxelSkyNow& Now)
	{
		return 1.f - FMath::SmoothStep(NightFull, SunsetShadows, static_cast<float>(Now.Sun.Z));
	}

	/** How brightly the sun lights the open sky, as a share of the day's, fading through dusk. */
	float SunlightOf(const FVoxelSkyNow& Now)
	{
		return FMath::SmoothStep(DuskEnd, DayStart, static_cast<float>(Now.Sun.Z));
	}

	/** The light at night: from the first moon when it is up and lit, and faintly from high above, once the sun has set. */
	struct FNightLight
	{
		FVector From = FVector::UpVector;
		/** A share of the sun's light. */
		float Share = 0.f;
		/** How wide it is (degrees): the moon's size when the moon gives most of it, wider as the glow from above takes over. */
		float Angle = NightSkyAngle;
	};

	FNightLight NightLightOf(const FVoxelSkyNow& Now)
	{
		const float Glow = NightLightShare.GetValueOnGameThread();
		const FVoxelMoonNow* Moon = Now.Moons.IsEmpty() ? nullptr : &Now.Moons[0];
		const float MoonShare = Moon ? FullMoonShare * Moon->Shine() : 0.f;
		const FVector MoonWay = Moon ? Moon->Direction * MoonShare : FVector::ZeroVector;
		const float FromMoon = MoonShare / FMath::Max(Glow + MoonShare, UE_SMALL_NUMBER);
		return {(FVector::UpVector * Glow + MoonWay).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector),
			(Glow + MoonShare) * SunDown(Now), FMath::Lerp(NightSkyAngle, Moon ? Moon->Size : NightSkyAngle, FromMoon)};
	}

	/** The night's light as the sky light spreads it, as a share of the day's open-sky light. */
	float NightAmbientOf(const FVoxelSkyNow& Now)
	{
		return NightLightOf(Now).Share * NightSkyLight.GetValueOnGameThread();
	}

	/** How brightly the open sky lights things, as a share of the day's: the sun's, fading through dusk, then the
	 *  night's light as the sky light spreads it, so things that light themselves match the land. */
	float DaylightOf(const FVoxelSkyNow& Now)
	{
		return FMath::Max(SunlightOf(Now), NightAmbientOf(Now));
	}

	/** The color of the sun's light through the air, brightest channel 1: nearly white high up, orange to red low down. */
	FLinearColor SunTint(const USkyAtmosphereComponent& Atmosphere, const FVector& ToSun)
	{
		const double Height = FMath::Max(ToSun.Z, LowestTintHeight);
		const FVector Across = FVector(ToSun.X, ToSun.Y, 0.0).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector Toward = Across * FMath::Sqrt(1.0 - Height * Height) + FVector::UpVector * Height;
		const FLinearColor Through = FAtmosphereSetup(Atmosphere).GetTransmittanceAtGroundLevel(Toward);
		FLinearColor Tint = Through / FMath::Max(FMath::Max3(Through.R, Through.G, Through.B), UE_SMALL_NUMBER);
		Tint.A = 1.f;
		return Tint;
	}

	template <typename ActorType>
	ActorType* FindFirst(UWorld& World)
	{
		TActorIterator<ActorType> It(&World);
		return It ? *It : nullptr;
	}

	/** Makes a light the one lighting the land (shadows, and the main light for translucency, water and fog) or not. */
	void SetLeading(UDirectionalLightComponent& Light, bool bLeads)
	{
		if (static_cast<bool>(Light.CastShadows) != bLeads) { Light.SetCastShadows(bLeads); }
		const int32 Priority = bLeads ? 1 : 0;
		if (Light.ForwardShadingPriority != Priority) { Light.SetForwardShadingPriority(Priority); }
	}
}

AVoxelSkyActor::AVoxelSkyActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Grade = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Grade"));
	Grade->SetupAttachment(RootComponent);
	Grade->bUnbound = true;
	Grade->Settings.bOverride_AutoExposureBias = true;
	Grade->Settings.bOverride_ColorSaturation = true;
	MoonLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("MoonLight"));
	MoonLight->SetupAttachment(RootComponent);
	MoonLight->SetMobility(EComponentMobility::Movable);
	// The atmosphere's second light: the night's light from the moon and from high above, so the sky and clouds glow
	// at night (NightLightOf); the moon disc draws the moon itself.
	MoonLight->bAtmosphereSunLight = true;
	MoonLight->AtmosphereSunLightIndex = 1;
	MoonLight->AtmosphereSunDiskColorScale = FLinearColor::Black;
	MoonLight->bUseTemperature = true;
	MoonLight->Temperature = MoonTemperature;
	MoonLight->Intensity = 0.f;
	MoonLight->CastShadows = false;
	Vault = CreateDefaultSubobject<USceneComponent>(TEXT("Vault"));
	Vault->SetupAttachment(RootComponent);
}

void AVoxelSkyActor::FindLevelSky(UWorld& World)
{
	if (const ADirectionalLight* Light = FindFirst<ADirectionalLight>(World))
	{
		Sun = Cast<UDirectionalLightComponent>(Light->GetLightComponent());
		SunIntensity = Sun->Intensity;
		Sun->SetMobility(EComponentMobility::Movable);
	}
	if (const ASkyLight* Sky = FindFirst<ASkyLight>(World))
	{
		SkyLight = Sky->GetLightComponent();
		SkyIntensity = SkyLight->Intensity;
		SkyLight->SetMobility(EComponentMobility::Movable);
	}
	if (const ASkyAtmosphere* Air = FindFirst<ASkyAtmosphere>(World))
	{
		Atmosphere = Air->GetComponent();
		LevelRadius = Atmosphere->BottomRadius;
		LevelTransformMode = static_cast<uint8>(Atmosphere->TransformMode);
		LevelGround = Atmosphere->GroundAlbedo;
	}
	UE_LOG(LogVoxelSky, Log, TEXT("Sky: sun intensity %.2f, sky light intensity %.2f (0 when the level has none), atmosphere %s"),
		SunIntensity, SkyIntensity, Atmosphere.IsValid() ? TEXT("found") : TEXT("missing"));
}

void AVoxelSkyActor::BeginDayAndNight(const FVoxelSkyCore& Core)
{
	Pole = Core.Pole();
	// Capture the sky as it changes, so the light around the player follows day and night.
	if (SkyLight.IsValid()) { SkyLight->SetRealTimeCapture(true); }
	UStaticMesh* Dome = LoadObject<UStaticMesh>(nullptr, TEXT("/CelestialVault/Meshes/SM_CelestialVault.SM_CelestialVault"));
	UMaterialInterface* DomeMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/CelestialVault/Materials/MI_CelestialVault.MI_CelestialVault"));
	if (!Dome || !DomeMaterial)
	{
		UE_LOG(LogVoxelSky, Error, TEXT("Sky: CelestialVault's content is missing; is the CelestialVault plugin enabled? No moon or stars."));
		return;
	}
	// A sky material (Is Sky) that draws the atmosphere and the sun's disc, with the Milky Way behind.
	DeepSky = NewObject<UStaticMeshComponent>(this, TEXT("DeepSky"));
	DeepSky->SetStaticMesh(Dome);
	UMaterialInstanceDynamic* DomeLook = UMaterialInstanceDynamic::Create(DomeMaterial, this);
	DomeLook->SetScalarParameterValue(TEXT("Constellations Intensity"), 0.f);
	DomeLook->SetScalarParameterValue(TEXT("Grid Intensity"), 0.f);
	DeepSky->SetMaterial(0, DomeLook);
	DeepSky->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	DeepSky->SetCastShadow(false);
	DeepSky->SetAffectDynamicIndirectLighting(false);
	DeepSky->bVisibleInRayTracing = false;
	DeepSky->SetupAttachment(Vault);
	DeepSky->SetRelativeScale3D(FVector(VaultScale));
	DeepSky->RegisterComponent();
	Stars = NewObject<UVoxelStarsComponent>(this, TEXT("Stars"));
	Stars->SetupAttachment(DeepSky);
	Stars->RegisterComponent();
	const int32 StarCount = Stars->Build();
	for (int32 Index = 0; Index < Core.MoonCount(); ++Index)
	{
		UVoxelMoonComponent* Moon = NewObject<UVoxelMoonComponent>(this, *FString::Printf(TEXT("Moon%d"), Index));
		if (!Moon->Setup()) { continue; }
		Moon->SetupAttachment(RootComponent);
		Moon->RegisterComponent();
		Moons.Add(Moon);
	}
	UE_LOG(LogVoxelSky, Log, TEXT("Sky: %d stars, %d moons"), StarCount, Moons.Num());
}

void AVoxelSkyActor::SetPlanet(double RadiusMeters, double SeaLevel)
{
	USkyAtmosphereComponent* Air = Atmosphere.Get();
	if (!Air) { return; }
	if (RadiusMeters <= 0)
	{
		RestoreLevelAtmosphere(*Air);
		return;
	}
	const float Radius = static_cast<float>(RadiusMeters / 1000.0);
	if (PlanetTop && *PlanetTop == SeaLevel && Air->BottomRadius == Radius) { return; }
	CurvePlanet(*Air, Radius, SeaLevel);
}

void AVoxelSkyActor::RestoreLevelAtmosphere(USkyAtmosphereComponent& Air)
{
	if (!PlanetTop) { return; }
	PlanetTop.Reset();
	Air.TransformMode = static_cast<ESkyAtmosphereTransformMode>(LevelTransformMode);
	Air.SetBottomRadius(LevelRadius);
	Air.SetGroundAlbedo(LevelGround);
	Air.MarkRenderStateDirty();
}

void AVoxelSkyActor::CurvePlanet(USkyAtmosphereComponent& Air, float Radius, double SeaLevel)
{
	const bool bWasLevel = !PlanetTop;
	PlanetTop = SeaLevel;
	Air.SetMobility(EComponentMobility::Movable);
	Air.TransformMode = ESkyAtmosphereTransformMode::PlanetTopAtComponentTransform;
	Air.SetBottomRadius(Radius);
	Air.SetWorldLocation(FVector(Air.GetComponentLocation().X, Air.GetComponentLocation().Y, SeaLevel));
	// Below the horizon the atmosphere shows its ground where far terrain has ended: a hazy blue grey, like far sea and land.
	if (bWasLevel) { Air.SetGroundAlbedo(FColor(60, 70, 80)); }
	Air.MarkRenderStateDirty();
}

void AVoxelSkyActor::Show(const FVoxelSkyNow* Now, const FVector& Camera, const FVoxelSkyWeather& Weather)
{
	// The far terrain's planet is round about the camera, so the atmosphere's is too; within 500 m nobody can tell.
	if (PlanetTop && Atmosphere.IsValid())
	{
		const FVector Top(Camera.X, Camera.Y, *PlanetTop);
		if (FVector::DistSquared(Atmosphere->GetComponentLocation(), Top) > FMath::Square(50000.0)) { Atmosphere->SetWorldLocation(Top); }
	}
	if (Now)
	{
		Turn(*Now, Camera);
		PickLeadingLight(*Now);
	}
	MeasureDaylight(Now);
	LightUp(Now, Weather);
}

void AVoxelSkyActor::MeasureDaylight(const FVoxelSkyNow* Now)
{
	Daylight = Now ? DaylightOf(*Now) : 1.f;
	DaylightColor = FLinearColor::White;
	if (!Now) { return; }
	// The sun's share in its color through the air, plus the night's: it fades from a sunset's red to the night's
	// light without a dark gap between them.
	const FLinearColor Tint = Atmosphere.IsValid() ? SunTint(*Atmosphere, Now->Sun) : FLinearColor::White;
	DaylightColor = Tint * SunlightOf(*Now) + FLinearColor::White * NightAmbientOf(*Now);
	DaylightColor.A = 1.f;
}

void AVoxelSkyActor::Turn(const FVoxelSkyNow& Now, const FVector& Camera)
{
	SetActorLocation(Camera);
	if (Sun.IsValid()) { Sun->SetWorldRotation((-Now.Sun).Rotation()); }
	const FNightLight Night = NightLightOf(Now);
	MoonLight->SetWorldRotation((-Night.From).Rotation());
	if (FMath::Abs(MoonLight->LightSourceAngle - Night.Angle) >= AngleStep) { MoonLight->SetLightSourceAngle(Night.Angle); }
	// At noon the vault's X axis points where the sky's equator crosses the south; it turns west from there.
	const FVector Meridian = (FVector::UpVector - Pole * FVector::DotProduct(Pole, FVector::UpVector)).GetSafeNormal();
	const FVector Across = Meridian * FMath::Cos(Now.Turn) - FVector::ForwardVector * FMath::Sin(Now.Turn);
	Vault->SetWorldRotation(FRotationMatrix::MakeFromXZ(Across, Pole).Rotator());
	for (int32 Index = 0; Index < Moons.Num() && Index < Now.Moons.Num(); ++Index)
	{
		Moons[Index]->Show(Now.Moons[Index], Now.Sun, Camera);
	}
}

void AVoxelSkyActor::PickLeadingLight(const FVoxelSkyNow& Now)
{
	const bool bSunUp = Now.Sun.Z > SunsetShadows;
	if (Sun.IsValid()) { SetLeading(*Sun, bSunUp); }
	SetLeading(*MoonLight, !bSunUp);
}

void AVoxelSkyActor::LightUp(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather)
{
	const float Gloom = Weather.Darkness;
	const float Dimmed = FMath::Lerp(1.f, StormLight, Gloom);
	const float Night = 1.f - Daylight;
	if (Sun.IsValid()) { Sun->SetIntensity(SunIntensity * Dimmed); }
	MoonLight->SetIntensity(Now ? SunIntensity * NightLightOf(*Now).Share * Dimmed : 0.f);
	if (SkyLight.IsValid())
	{
		const float NightFill = Now ? FMath::Lerp(1.f, NightSkyLight.GetValueOnGameThread(), SunDown(*Now)) : 1.f;
		SkyLight->SetIntensity(SkyIntensity * FMath::Lerp(1.f, StormSkyLight, Gloom) * (1.f + FlashSkyLight * Weather.Flash) * NightFill);
	}
	Grade->Settings.AutoExposureBias = DarkestExposure * Gloom + NightExposure.GetValueOnGameThread() * Night + FlashExposure * Weather.Flash;
	const float Saturation = FMath::Lerp(1.f, DullestSaturation, Gloom) * FMath::Lerp(1.f, NightSaturation, Night);
	Grade->Settings.ColorSaturation = FVector4(1.0, 1.0, 1.0, Saturation);
}
