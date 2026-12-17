#include "Sky/VoxelSkyCore.h"

#include "Bridge/VoxelBridgeConversions.h"

namespace
{
	/** A moon's height (sine) where its light starts, and where it is high enough to light fully. */
	constexpr float MoonRise = -0.05f;
	constexpr float MoonHigh = 0.15f;
}

float FVoxelMoonNow::Shine() const
{
	return Lit * FMath::SmoothStep(MoonRise, MoonHigh, static_cast<float>(Direction.Z));
}

TSharedPtr<FVoxelSkyCore, ESPMode::ThreadSafe> FVoxelSkyCore::Create(const TArray<FDefinitionFileType>& Files, const FString& WorldType, FString& Error)
{
	FVoxelBridgeStrings Strings;
	TArray<VtDefinitionFile> RawFiles;
	for (const auto& File : Files) { RawFiles.Add({Strings.Add(File.Path), Strings.Add(File.Text)}); }
	char* RawError = nullptr;
	VtSky* Sky = vt_sky_new(RawFiles.GetData(), RawFiles.Num(), Strings.Add(WorldType), &RawError);
	if (!Sky)
	{
		if (RawError)
		{
			Error = UTF8_TO_TCHAR(RawError);
			vt_free_error(RawError);
		}
		return nullptr;
	}
	return MakeShareable(new FVoxelSkyCore(Sky));
}

FVoxelSkyCore::FVoxelSkyCore(VtSky* InSky)
	: Sky(InSky)
{
	const VtSkyInfo Info = vt_sky_info(Sky);
	DaySeconds = Info.day_seconds;
	Moons = static_cast<int32>(Info.moon_count);
	SkyPole = ToUnreal(Info.pole, 1.0);
}

FVoxelSkyCore::~FVoxelSkyCore()
{
	vt_sky_free(Sky);
}

FVoxelSkyNow FVoxelSkyCore::At(double Utc, double Offset, TOptional<double> HeldTime) const
{
	VtSkyNow Raw = vt_sky_now(Sky, Utc, Offset);
	if (HeldTime)
	{
		Utc = (static_cast<double>(Raw.day) + *HeldTime) * DaySeconds - Offset;
		Raw = vt_sky_now(Sky, Utc, Offset);
	}
	FVoxelSkyNow Now;
	Now.Day = Raw.day;
	Now.Time = Raw.time;
	Now.Turn = Raw.turn;
	Now.Seconds = Utc + Offset;
	Now.Sun = ToUnreal(Raw.sun, 1.0);
	for (int32 Index = 0; Index < Moons; ++Index)
	{
		const VtMoonNow Moon = vt_sky_moon(Sky, static_cast<uint32_t>(Index), Utc, Offset);
		Now.Moons.Add({ToUnreal(Moon.direction, 1.0), static_cast<float>(Moon.age), static_cast<float>(Moon.lit), static_cast<float>(Moon.size)});
	}
	return Now;
}

double FVoxelSkyCore::UtcNow()
{
	return (FDateTime::UtcNow() - FDateTime(1970, 1, 1)).GetTotalSeconds();
}
