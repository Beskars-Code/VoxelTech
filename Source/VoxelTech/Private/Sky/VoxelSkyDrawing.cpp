#include "Sky/VoxelSkyDrawing.h"

#include "HAL/IConsoleManager.h"
#include "Sky/VoxelSkyActor.h"
#include "Sky/VoxelSkyCore.h"
#include "VoxelLightWorld.h"
#include "VoxelSkyPass.h"

namespace
{
	TAutoConsoleVariable<float> SunSize(TEXT("voxel.Sky.SunSize"), 8.f,
		TEXT("How wide the sun's ball of cubes is drawn (degrees); a moon is as wide as its world's sky section says."));
	TAutoConsoleVariable<float> MoonSize(TEXT("voxel.Sky.MoonSize"), 0.f,
		TEXT("Draws every moon this wide (degrees) on this machine, to try a size before the world's sky section changes; 0 keeps the world's."));
	TAutoConsoleVariable<float> CloudHeight(TEXT("voxel.Sky.CloudHeight"), 560.f,
		TEXT("Height of the blocky clouds' bottom (blocks): 380 above Terra's sea, above all but its highest peaks."));
	TAutoConsoleVariable<float> StarShine(TEXT("voxel.Sky.Stars"), 1.f,
		TEXT("How bright the stars are at night (0 hides them)."));
	TAutoConsoleVariable<float> AuroraShine(TEXT("voxel.Sky.Aurora"), 1.f,
		TEXT("How bright the aurora is over cold places at night (0 hides it)."));
	TAutoConsoleVariable<float> CloudReach(TEXT("voxel.Sky.CloudReach"), 3200.f,
		TEXT("How far the clouds reach (blocks along the ray): the farthest fade into the sky over the last five eighths."));
	TAutoConsoleVariable<float> ClearClouds(TEXT("voxel.Sky.ClearClouds"), 0.15f,
		TEXT("Share of the cloud layer's cells holding a cloud with no weather clouds; the weather's cloud amount fills it up to a closed deck."));

	/** The sun's face: this many times as bright as a white block in its light, so it blooms and feeds the light shafts
	 *  while its cubes still read. Its glow beside it (a share of the face) and how far that reaches (in its half widths). */
	constexpr float SunFace = 5.f;
	constexpr float SunGlow = 0.15f;
	constexpr float SunGlowReach = 1.6f;
	/** A moon's face, as a share of the sun's light (a full moon lights the land with 0.02 of it), its color
	 *  temperature, and its glow, as for the sun but growing with how much of it is lit. */
	constexpr float MoonFace = 0.1f;
	constexpr float MoonTemperature = 7800.f;
	constexpr float MoonGlow = 0.05f;
	constexpr float MoonGlowReach = 2.5f;
	/** The brightest star's light and the aurora's at full, as shares of the sun's light. */
	constexpr float StarLight = 0.006f;
	constexpr float AuroraLight = 0.08f;
	/** The aurora's color at the bottom of its curtains and high up. */
	const FLinearColor AuroraLow(0.12f, 1.f, 0.5f);
	const FLinearColor AuroraHigh(0.62f, 0.22f, 1.f);
	/** Temperatures (the weather's scale, 0.3 is 0 C) below which the aurora starts to show, and where it is full. */
	constexpr float AuroraWarmest = 0.3f;
	constexpr float AuroraFull = 0.18f;
	/** The sun's height (sine) where stars and the aurora start to show and where they are full. */
	constexpr float StarsStart = 0.f;
	constexpr float StarsFull = -0.12f;
	/** The clouds: thickness in fair weather and how much a storm adds, the width of a cell, and how fast the wind
	 *  carries them (blocks per second east and south, the same everywhere and for everyone). */
	constexpr float CloudThickness = 14.f;
	constexpr float StormThickness = 10.f;
	constexpr float CloudCell = 24.f;
	const FVector2d CloudWind(1.2, 0.35);
	/** How much light a cloud sends back; the open sky's share of it (less than the sun's, so a low sun colors them);
	 *  at night only this share of the open sky's light (which is raised at night so the sides of things are not black)
	 *  reaches them. Far clouds start fading into the sky at this share of their reach. */
	constexpr float CloudWhite = 0.9f;
	constexpr float CloudSkyShare = 0.75f;
	constexpr float NightCloudSky = 0.9f;
	/** How the weather's cloud amount fills the layer: its cube, so fair weather's few clouds stay few while rain and
	 *  storms close the deck. */
	constexpr float CloudFill = 3.f;
	constexpr float CloudFadeShare = 0.375f;
	/** What twinkles and drifts follows the clock wrapped to this many seconds (about 18 hours), so a float holds it. */
	constexpr double ClockWrap = 65536.0;

	/** A moon's sunlit side: from behind it at new moon, from its west side as it waxes, from the camera's side when full,
	 *  from its east side as it wanes (Age: share of its cycle since new). */
	FVector3f TowardMoonlight(const FVector& Toward, float Age)
	{
		const FVector West = -FVector::ForwardVector;
		FVector Side = West - Toward * FVector::DotProduct(West, Toward);
		if (!Side.Normalize()) { Side = (FVector::UpVector - Toward * Toward.Z).GetSafeNormal(); }
		const double Phase = UE_DOUBLE_TWO_PI * Age;
		return FVector3f(Toward * FMath::Cos(Phase) + Side * FMath::Sin(Phase));
	}

	void AddBodies(const FVoxelSkyNow& Now, const FVoxelSkyLightNow& Sky, FVoxelSkyParams& Params)
	{
		FVoxelSkyBody& Sun = Params.Bodies.AddDefaulted_GetRef();
		Sun.Direction = FVector3f(Now.Sun);
		Sun.Size = SunSize.GetValueOnGameThread();
		Sun.Light = Sky.Sunlight * (SunFace / UE_PI);
		Sun.Glow = SunGlow;
		Sun.GlowReach = SunGlowReach;
		Sun.Seed = 1;
		const FLinearColor MoonColor = FLinearColor::MakeFromColorTemperature(MoonTemperature);
		for (int32 Index = 0; Index < Now.Moons.Num(); ++Index)
		{
			const FVoxelMoonNow& Moon = Now.Moons[Index];
			FVoxelSkyBody& Body = Params.Bodies.AddDefaulted_GetRef();
			Body.Direction = FVector3f(Moon.Direction);
			Body.Size = MoonSize.GetValueOnGameThread() > 0.f ? MoonSize.GetValueOnGameThread() : Moon.Size;
			Body.Light = MoonColor * (Sky.SunIntensity * MoonFace);
			Body.TowardLight = TowardMoonlight(Moon.Direction, Moon.Age);
			Body.Glow = MoonGlow * Moon.Lit;
			Body.GlowReach = MoonGlowReach;
			Body.Seed = 101u + static_cast<uint32>(Index);
		}
	}

}

FVoxelSkyClouds VoxelSkyCloudsOf(const FVoxelSkyNow* Now, const FVoxelLightParams& Light, const FVoxelSkyWeather& Weather)
{
	FVoxelSkyClouds Clouds;
	Clouds.Bottom = CloudHeight.GetValueOnGameThread();
	Clouds.Thickness = CloudThickness + StormThickness * Weather.Darkness;
	Clouds.CellSize = CloudCell;
	const float Fill = FMath::Pow(FMath::Clamp(Weather.Clouds, 0.f, 1.f), CloudFill);
	Clouds.Coverage = FMath::Lerp(FMath::Clamp(ClearClouds.GetValueOnGameThread(), 0.f, 1.f), 1.f, Fill);
	Clouds.Darkness = Weather.Darkness;
	Clouds.Drift = CloudWind * (Now ? Now->Seconds : 0.0);
	Clouds.Seed = Weather.Seed;
	// A white cloud top sends back its share of the light falling on it, spread over the half of the sky it faces.
	const float Day = Now ? FMath::SmoothStep(StarsFull, StarsStart, static_cast<float>(Now->Sun.Z)) : 1.f;
	Clouds.SkyLight = Light.SkyAmbient * (CloudWhite / UE_PI * CloudSkyShare * FMath::Lerp(NightCloudSky, 1.f, Day));
	Clouds.SunLight = Light.LightColor * (CloudWhite / UE_PI);
	Clouds.TowardSun = Light.TowardLight;
	Clouds.FadeEnd = FMath::Max(CloudReach.GetValueOnGameThread(), 100.f);
	Clouds.FadeStart = Clouds.FadeEnd * CloudFadeShare;
	return Clouds;
}

FVoxelSkyDrawing::FVoxelSkyDrawing(UWorld& World)
	: Pass(MakeUnique<FVoxelSkyPass>(World))
{
}

FVoxelSkyDrawing::~FVoxelSkyDrawing() = default;

void FVoxelSkyDrawing::Show(const FVoxelSkyNow* Now, const FVoxelLightParams& Light, const FVoxelSkyLightNow& Sky, const FVoxelSkyWeather& Weather)
{
	FVoxelSkyParams Params;
	Params.Clouds = Light.Clouds;
	if (Now)
	{
		AddBodies(*Now, Sky, Params);
		const float Night = 1.f - FMath::SmoothStep(StarsFull, StarsStart, static_cast<float>(Now->Sun.Z));
		Params.Stars.Brightness = Night * Sky.SunIntensity * StarLight * FMath::Max(StarShine.GetValueOnGameThread(), 0.f);
		Params.Stars.WorldToSky = Sky.WorldToSky;
		const float Cold = 1.f - FMath::SmoothStep(AuroraFull, AuroraWarmest, Weather.Temperature);
		Params.Aurora.Brightness = Night * Cold * (1.f - Weather.Darkness) * Sky.SunIntensity * AuroraLight
			* FMath::Max(AuroraShine.GetValueOnGameThread(), 0.f);
		Params.Aurora.Low = AuroraLow;
		Params.Aurora.High = AuroraHigh;
		Params.Seconds = static_cast<float>(FMath::Fmod(Now->Seconds, ClockWrap));
	}
	Pass->Set(Params);
}
