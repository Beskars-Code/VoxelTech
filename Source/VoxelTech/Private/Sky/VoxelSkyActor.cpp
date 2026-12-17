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
#include "Lighting/VoxelLightingSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Sky/VoxelSkyCore.h"
#include "Sky/VoxelSkySubsystem.h"
#include "VoxelLightWorld.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelSky, Log, All);

namespace
{
	/** The Milky Way dome mesh has radius 100; this puts it 400,000 km out, as CelestialVault does. */
	constexpr double VaultScale = 4.0e8;
	/** A full moon's light as a share of the sun's, and its color temperature (a little blue). */
	constexpr float FullMoonShare = 0.02f;
	constexpr float MoonTemperature = 7800.f;
	/** In a full storm: the sun and moon's share of their light, and the open sky's. */
	constexpr float StormLight = 0.06f;
	constexpr float StormSkyLight = 0.5f;
	/** Exposure (in stops) and color saturation in a full storm, so storms look dark despite auto-exposure. */
	constexpr float DarkestExposure = -1.8f;
	constexpr float DullestSaturation = 0.7f;
	/** Exposure on the darkest night (stops) and its color saturation, so night stays night instead of being brightened back to day. */
	TAutoConsoleVariable<float> NightExposure(TEXT("voxel.Sky.NightExposure"), -1.f,
		TEXT("Exposure change in stops on the darkest night, so auto-exposure does not brighten night back to day."));
	constexpr float NightSaturation = 0.6f;
	/** The picture's color at night, as shader packs paint moonlight: cooler and bluer (times each channel). */
	const FLinearColor NightGain(0.88f, 0.94f, 1.08f);
	/** The faint light from high above on any night (starlight and the night sky's glow), as a share of the sun's, so a moonless night is dark but readable. */
	TAutoConsoleVariable<float> NightLightShare(TEXT("voxel.Sky.NightLight"), 0.012f,
		TEXT("Light from high above at night, as a share of the sun's (a full moon adds 0.02), so a moonless night stays readable."));
	/** The open sky's light at night, times the night's light: night light comes from the whole sky, so it reaches the
	 *  sides and undersides of things, not only their tops. Sky light levels keep it out of caves. */
	TAutoConsoleVariable<float> NightSkyLight(TEXT("voxel.Sky.NightSkyLight"), 8.f,
		TEXT("The open sky's ambient light at night, times the night's light, so the sides of things are not black at night."));
	/** The night's share in the haze's light (GetDaylightColor) and its color: at night the haze glows far less than the
	 *  open sky lights shade (raised so the sides of things are not black), and in the moon's blue. */
	constexpr float NightHaze = 0.3f;
	const FLinearColor NightHazeTint(0.55f, 0.65f, 1.f);
	/** At a full lightning flash: the exposure added (in stops) and the open sky's extra light (times its own). */
	constexpr float FlashExposure = 1.5f;
	constexpr float FlashSkyLight = 6.f;
	/** The sun casts shadows until it is this far below the horizon (sine of its height); then the night's light does,
	 *  growing to full by NightFull. Only one of them lights the land at a time. */
	constexpr float SunsetShadows = -0.02f;
	constexpr float NightFull = -0.1f;
	/** How wide the night's light is (degrees) when it comes only from high above, so a moonless night casts soft
	 *  shadows instead of a noon sun's; the moon's own light is as wide as the moon. */
	constexpr float NightSkyAngle = 40.f;
	/** The smallest change of the night light's width (degrees) worth applying: each change rebuilds the light. */
	constexpr float AngleStep = 1.f;
	TAutoConsoleVariable<float> AmbientShare(TEXT("voxel.Sky.Ambient"), 0.2f,
		TEXT("The open sky's light on a surface under full sky light, as a share of the sun's: how bright shade is."));
	TAutoConsoleVariable<float> BlockLightShare(TEXT("voxel.Sky.BlockLight"), 1.2f,
		TEXT("Block light at level 15 (beside a torch) as a share of the sun's light."));
	TAutoConsoleVariable<float> SunRadius(TEXT("voxel.Sky.SunRadius"), 1.5f,
		TEXT("How wide the sun is seen for its shadows (half its angle, degrees): wider makes softer shadows."));
	/** God rays: the sun's light shafts over bright sky behind things, warm, and the dimming around what blocks it. */
	TAutoConsoleVariable<float> GodRays(TEXT("voxel.Sky.GodRays"), 0.7f,
		TEXT("How bright the sun's god rays are over the sky behind trees and hills (the sun's light shaft bloom scale)."));
	constexpr float ShaftBloomThreshold = 0.1f;
	const FColor ShaftTint(255, 214, 170);
	constexpr float ShaftDarkness = 0.4f;
	/** Golden hour, as shader packs paint it: low in the sky the sun's light turns warmer than the air alone makes it,
	 *  fading out by GoldenTop (sine of its height). */
	TAutoConsoleVariable<float> GoldenWarmth(TEXT("voxel.Sky.GoldenWarmth"), 0.85f,
		TEXT("How much warmer the sun's light turns low in the sky than the air alone makes it (0 to 1): golden hour."));
	const FLinearColor GoldenTint(1.f, 0.6f, 0.32f);
	constexpr float GoldenTop = 0.4f;
	/** The sky itself at golden hour: the atmosphere's blue sky turns pink and lavender toward the horizon, as shader
	 *  packs paint it, by tinting its luminance (the land's light has its own golden warmth above). */
	TAutoConsoleVariable<float> GoldenSky(TEXT("voxel.Sky.GoldenSky"), 0.8f,
		TEXT("How pink the sky turns at golden hour (0 to 1): the sky's color is tinted toward pink and lavender."));
	const FLinearColor GoldenSkyTint(1.f, 0.82f, 0.88f);
	/** The smallest change of the sky's tint worth applying: each change rebuilds the atmosphere. */
	constexpr float SkyTintStep = 0.01f;
	/** Exposure added while the sun is low (stops): with the sun or its glint in view, auto-exposure would darken a
	 *  golden-hour sky to navy, where shader packs keep it bright and pastel. */
	TAutoConsoleVariable<float> GoldenExposure(TEXT("voxel.Sky.GoldenExposure"), 0.6f,
		TEXT("Exposure added (stops) while the sun is low, so the sky around a low sun stays bright."));
	/** The picture's grade over the day: bloom around bright things, contrast and color saturation (times storms' and
	 *  the night's dulling). */
	TAutoConsoleVariable<float> Bloom(TEXT("voxel.Sky.Bloom"), 1.1f,
		TEXT("How strongly bright things (the sun, glints, lamps) glow (the post process bloom intensity)."));
	TAutoConsoleVariable<float> Contrast(TEXT("voxel.Sky.Contrast"), 1.08f, TEXT("The picture's contrast (1 leaves it)."));
	TAutoConsoleVariable<float> Saturation(TEXT("voxel.Sky.Saturation"), 1.f, TEXT("The picture's color saturation in fair daylight (1 leaves it)."));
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

	/** How deep in the golden hour a sun this high (sine) is: 0 from GoldenTop up, 1 at the horizon. */
	float GoldenHourOf(double Height)
	{
		return 1.f - FMath::SmoothStep(static_cast<float>(LowestTintHeight), GoldenTop, static_cast<float>(Height));
	}

	/** How much of GoldenSkyTint the sky shows for a sun this high (sine): none high up or once the night has come,
	 *  all at the horizon. */
	float GoldenSkyOf(double Height)
	{
		const float Dusk = FMath::SmoothStep(DuskEnd, 0.f, static_cast<float>(Height));
		return GoldenHourOf(Height) * Dusk * FMath::Clamp(GoldenSky.GetValueOnGameThread(), 0.f, 1.f);
	}

	/** The golden hour's extra warmth for a sun this high (sine): none high up, GoldenTint's share near the horizon. */
	FLinearColor GoldenOf(double Height)
	{
		return FMath::Lerp(FLinearColor::White, GoldenTint, FMath::Clamp(GoldenWarmth.GetValueOnGameThread(), 0.f, 1.f) * GoldenHourOf(Height));
	}

	/** The share of the sun's light that comes through the air, with the golden hour's warmth: nearly white high up,
	 *  dimmer and orange to red low down, read as if the sun stood at least LowestTintHeight high. */
	FLinearColor SunThroughAir(const USkyAtmosphereComponent& Atmosphere, const FVector& ToSun)
	{
		const double Height = FMath::Max(ToSun.Z, LowestTintHeight);
		const FVector Across = FVector(ToSun.X, ToSun.Y, 0.0).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector Toward = Across * FMath::Sqrt(1.0 - Height * Height) + FVector::UpVector * Height;
		return FAtmosphereSetup(Atmosphere).GetTransmittanceAtGroundLevel(Toward) * GoldenOf(Height);
	}

	/** The color of the sun's light through the air, brightest channel 1: nearly white high up, orange to red low down. */
	FLinearColor SunTint(const USkyAtmosphereComponent& Atmosphere, const FVector& ToSun)
	{
		const FLinearColor Through = SunThroughAir(Atmosphere, ToSun);
		FLinearColor Tint = Through / FMath::Max(FMath::Max3(Through.R, Through.G, Through.B), UE_SMALL_NUMBER);
		Tint.A = 1.f;
		return Tint;
	}

	/** The open sky's light color by the sun's height (sine): blue white by day, peach and lavender at golden hour,
	 *  purple at dusk, deep blue at night, as shader packs tint shade. */
	struct FAmbientStop
	{
		float Height;
		FLinearColor Color;
	};

	const FAmbientStop AmbientStops[] = {
		{-0.15f, FLinearColor(0.32f, 0.42f, 0.95f)},
		{-0.02f, FLinearColor(0.62f, 0.50f, 0.95f)},
		{0.08f, FLinearColor(0.95f, 0.70f, 0.85f)},
		{0.25f, FLinearColor(0.80f, 0.82f, 0.95f)},
		{0.45f, FLinearColor(0.62f, 0.74f, 1.00f)},
	};

	FLinearColor AmbientColorAt(float Height)
	{
		if (Height <= AmbientStops[0].Height) { return AmbientStops[0].Color; }
		for (int32 Index = 1; Index < UE_ARRAY_COUNT(AmbientStops); ++Index)
		{
			const FAmbientStop& Upper = AmbientStops[Index];
			if (Height > Upper.Height) { continue; }
			const FAmbientStop& Lower = AmbientStops[Index - 1];
			return FMath::Lerp(Lower.Color, Upper.Color, (Height - Lower.Height) / (Upper.Height - Lower.Height));
		}
		return AmbientStops[UE_ARRAY_COUNT(AmbientStops) - 1].Color;
	}

	template <typename ActorType>
	ActorType* FindFirst(UWorld& World)
	{
		TActorIterator<ActorType> It(&World);
		return It ? *It : nullptr;
	}

	/** Makes a light the main light for translucency and fog or not (the voxel lighting casts the shadows). */
	void SetLeading(UDirectionalLightComponent& Light, bool bLeads)
	{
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
	Grade->Settings.bOverride_ColorContrast = true;
	Grade->Settings.bOverride_BloomIntensity = true;
	Grade->Settings.bOverride_ColorGain = true;
	MoonLight = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("MoonLight"));
	MoonLight->SetupAttachment(RootComponent);
	MoonLight->SetMobility(EComponentMobility::Movable);
	// The atmosphere's second light: the night's light from the moon and from high above, so the sky glows at night
	// (NightLightOf); the sky drawing draws the moon itself.
	MoonLight->bAtmosphereSunLight = true;
	MoonLight->AtmosphereSunLightIndex = 1;
	MoonLight->AtmosphereSunDiskColorScale = FLinearColor::Black;
	MoonLight->bUseTemperature = true;
	MoonLight->Temperature = MoonTemperature;
	MoonLight->Intensity = 0.f;
	MoonLight->CastShadows = false;
	// The voxel lighting (Source/VoxelLightRendering) lights surfaces: Unreal's lights only light the sky.
	MoonLight->DiffuseScale = 0.f;
	MoonLight->SpecularScale = 0.f;
	Vault = CreateDefaultSubobject<USceneComponent>(TEXT("Vault"));
	Vault->SetupAttachment(RootComponent);
}

void AVoxelSkyActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// The sky pass hooks the renderer: let go of it with the world, not when the actor is collected.
	Drawing.Reset();
	Super::EndPlay(EndPlayReason);
}

void AVoxelSkyActor::FindLevelSky(UWorld& World)
{
	if (const ADirectionalLight* Light = FindFirst<ADirectionalLight>(World))
	{
		Sun = Cast<UDirectionalLightComponent>(Light->GetLightComponent());
		SunIntensity = Sun->Intensity;
		Sun->SetMobility(EComponentMobility::Movable);
		// The voxel lighting lights surfaces and casts the shadows: the sun lights the sky, the clouds and its god rays.
		Sun->SetCastShadows(false);
		Sun->SetDiffuseScale(0.f);
		Sun->SetSpecularScale(0.f);
		Sun->SetEnableLightShaftBloom(true);
		Sun->SetBloomScale(GodRays.GetValueOnGameThread());
		Sun->SetBloomThreshold(ShaftBloomThreshold);
		Sun->SetBloomTint(ShaftTint);
		Sun->SetEnableLightShaftOcclusion(true);
		Sun->SetOcclusionMaskDarkness(ShaftDarkness);
		// The sky drawing draws the sun as a ball of cubes: the atmosphere keeps only the sun's light.
		Sun->SetAtmosphereSunDiskColorScale(FLinearColor::Black);
	}
	if (const ASkyLight* Sky = FindFirst<ASkyLight>(World))
	{
		USkyLightComponent* SkyLight = Sky->GetLightComponent();
		SkyLight->SetMobility(EComponentMobility::Movable);
		// The voxel lighting's sky light levels light shade and keep caves dark: Unreal's sky light stays off.
		SkyLight->SetRealTimeCapture(false);
		SkyLight->SetIntensity(0.f);
	}
	if (const ASkyAtmosphere* Air = FindFirst<ASkyAtmosphere>(World))
	{
		Atmosphere = Air->GetComponent();
		Atmosphere->SetMobility(EComponentMobility::Movable);
		LevelRadius = Atmosphere->BottomRadius;
		LevelTransformMode = static_cast<uint8>(Atmosphere->TransformMode);
		LevelGround = Atmosphere->GroundAlbedo;
		LevelSkyLuminance = Atmosphere->SkyLuminanceFactor;
	}
	UE_LOG(LogVoxelSky, Log, TEXT("Sky: sun intensity %.2f, atmosphere %s"),
		SunIntensity, Atmosphere.IsValid() ? TEXT("found") : TEXT("missing"));
	Drawing = MakeUnique<FVoxelSkyDrawing>(World);
}

void AVoxelSkyActor::BeginDayAndNight(const FVoxelSkyCore& Core)
{
	Pole = Core.Pole();
	UStaticMesh* Dome = LoadObject<UStaticMesh>(nullptr, TEXT("/CelestialVault/Meshes/SM_CelestialVault.SM_CelestialVault"));
	UMaterialInterface* DomeMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/CelestialVault/Materials/MI_CelestialVault.MI_CelestialVault"));
	if (!Dome || !DomeMaterial)
	{
		UE_LOG(LogVoxelSky, Error, TEXT("Sky: CelestialVault's content is missing; is the CelestialVault plugin enabled? No Milky Way."));
		return;
	}
	// A sky material (Is Sky) that draws the atmosphere, with the Milky Way behind.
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
	UE_LOG(LogVoxelSky, Log, TEXT("Sky: day and night with %d moons"), Core.MoonCount());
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
	TintSky(Now, Weather);
	HandLight(Now, Weather);
}

void AVoxelSkyActor::MeasureDaylight(const FVoxelSkyNow* Now)
{
	Daylight = Now ? DaylightOf(*Now) : 1.f;
	DaylightColor = FLinearColor::White;
	if (!Now) { return; }
	// The sun's share in its color through the air, plus the night's: it fades from a sunset's red to the night's
	// moonlit blue without a dark gap between them.
	const FLinearColor Tint = Atmosphere.IsValid() ? SunTint(*Atmosphere, Now->Sun) : FLinearColor::White;
	DaylightColor = Tint * SunlightOf(*Now) + NightHazeTint * (NightAmbientOf(*Now) * NightHaze);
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
	const float Golden = Now ? GoldenHourOf(Now->Sun.Z) * SunlightOf(*Now) : 0.f;
	Grade->Settings.AutoExposureBias = DarkestExposure * Gloom + NightExposure.GetValueOnGameThread() * Night + FlashExposure * Weather.Flash
		+ GoldenExposure.GetValueOnGameThread() * Golden * (1.f - Gloom);
	const float Vivid = Saturation.GetValueOnGameThread() * FMath::Lerp(1.f, DullestSaturation, Gloom) * FMath::Lerp(1.f, NightSaturation, Night);
	Grade->Settings.ColorSaturation = FVector4(1.0, 1.0, 1.0, Vivid);
	const FLinearColor Moonlit = FMath::Lerp(FLinearColor::White, NightGain, Night);
	Grade->Settings.ColorGain = FVector4(Moonlit.R, Moonlit.G, Moonlit.B, 1.0);
	Grade->Settings.ColorContrast = FVector4(1.0, 1.0, 1.0, Contrast.GetValueOnGameThread());
	Grade->Settings.BloomIntensity = Bloom.GetValueOnGameThread();
	const float Rays = GodRays.GetValueOnGameThread();
	if (Sun.IsValid() && Sun->BloomScale != Rays) { Sun->SetBloomScale(Rays); }
}

void AVoxelSkyActor::TintSky(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather)
{
	USkyAtmosphereComponent* Air = Atmosphere.Get();
	if (!Air) { return; }
	const float Golden = Now ? GoldenSkyOf(Now->Sun.Z) * (1.f - Weather.Darkness) : 0.f;
	const FLinearColor Tint = LevelSkyLuminance * FMath::Lerp(FLinearColor::White, GoldenSkyTint, Golden);
	if (!Tint.Equals(Air->SkyLuminanceFactor, SkyTintStep)) { Air->SetSkyLuminanceFactor(Tint); }
}

void AVoxelSkyActor::HandLight(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather)
{
	FVoxelLightParams Params;
	const float Dimmed = FMath::Lerp(1.f, StormLight, Weather.Darkness);
	AimLight(Now, Dimmed, Params);
	Params.SkyAmbient = OpenSkyAmbient(Now, Weather);
	Params.BlockLight = FLinearColor::White * SunIntensity * BlockLightShare.GetValueOnGameThread();
	Params.Clouds = VoxelSkyCloudsOf(Now, Params, Weather);
	if (UVoxelLightingSubsystem* Lighting = GetWorld() ? GetWorld()->GetSubsystem<UVoxelLightingSubsystem>() : nullptr)
	{
		Lighting->SetLightParams(Params);
	}
	ShareLight(Params);
	if (Drawing)
	{
		FVoxelSkyLightNow Sky;
		Sky.SunIntensity = SunIntensity;
		Sky.Sunlight = Now && Atmosphere.IsValid() ? SunThroughAir(*Atmosphere, Now->Sun) * SunIntensity * Dimmed : FLinearColor::Black;
		Sky.WorldToSky = FMatrix44f(FRotationMatrix(Vault->GetComponentRotation()).GetTransposed());
		Drawing->Show(Now, Params, Sky, Weather);
	}
}

void AVoxelSkyActor::AimLight(const FVoxelSkyNow* Now, float Dimmed, FVoxelLightParams& Params) const
{
	if (!Now)
	{
		// A world without a sky: the level's sun as it stands.
		const FVector Toward = Sun.IsValid() ? -Sun->GetForwardVector() : FVector::UpVector;
		Params.TowardLight = FVector3f(Toward);
		Params.LightColor = FLinearColor::White * SunIntensity * Dimmed;
		Params.LightRadiusDegrees = SunRadius.GetValueOnGameThread();
	}
	else if (Now->Sun.Z > SunsetShadows)
	{
		// The sun's light through the air: nearly white high up, dimmer and red as it sets.
		const FLinearColor Through = Atmosphere.IsValid() ? FAtmosphereSetup(*Atmosphere).GetTransmittanceAtGroundLevel(Now->Sun) : FLinearColor::White;
		Params.TowardLight = FVector3f(Now->Sun);
		Params.LightColor = Through * GoldenOf(Now->Sun.Z) * SunIntensity * Dimmed;
		Params.LightRadiusDegrees = SunRadius.GetValueOnGameThread();
	}
	else
	{
		const FNightLight Night = NightLightOf(*Now);
		Params.TowardLight = FVector3f(Night.From);
		Params.LightColor = FLinearColor::MakeFromColorTemperature(MoonTemperature) * SunIntensity * Night.Share * Dimmed;
		Params.LightRadiusDegrees = Night.Angle * 0.5f;
	}
	Params.LightColor.A = 1.f;
}

FLinearColor AVoxelSkyActor::OpenSkyAmbient(const FVoxelSkyNow* Now, const FVoxelSkyWeather& Weather) const
{
	const float Height = Now ? static_cast<float>(Now->Sun.Z) : 1.f;
	const float Open = SunIntensity * AmbientShare.GetValueOnGameThread() * Daylight
		* FMath::Lerp(1.f, StormSkyLight, Weather.Darkness) * (1.f + FlashSkyLight * Weather.Flash);
	FLinearColor Ambient = AmbientColorAt(Height) * Open;
	Ambient.A = 1.f;
	return Ambient;
}

void AVoxelSkyActor::ShareLight(const FVoxelLightParams& Params)
{
	if (!bLightValuesLoaded)
	{
		bLightValuesLoaded = true;
		LightValues = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Lighting/MPC_Light.MPC_Light"));
		if (!LightValues)
		{
			UE_LOG(LogVoxelSky, Error, TEXT("Sky: /Game/Lighting/MPC_Light is missing; run Tools/assets/setup_lighting_assets.py with the editor closed. Water keeps its default light."));
		}
	}
	UMaterialParameterCollectionInstance* Values = LightValues ? GetWorld()->GetParameterCollectionInstance(LightValues) : nullptr;
	if (!Values) { return; }
	Values->SetVectorParameterValue(TEXT("TowardLight"), FLinearColor(Params.TowardLight.X, Params.TowardLight.Y, Params.TowardLight.Z, 0.f));
	Values->SetVectorParameterValue(TEXT("LightColor"), Params.LightColor);
	Values->SetVectorParameterValue(TEXT("SkyAmbient"), Params.SkyAmbient);
	Values->SetScalarParameterValue(TEXT("SkyShare"), 1.f - GetWorld()->GetSubsystem<UVoxelSkySubsystem>()->GetUnderRock());
}
