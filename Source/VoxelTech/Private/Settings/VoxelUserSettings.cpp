#include "Settings/VoxelUserSettings.h"

#include "AudioDevice.h"
#include "Dev/VoxelPlaytestSubsystem.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Scalability.h"

namespace
{
	/** Below what the console and the command line set, so a playtest's -Commands still win. */
	void SetVariable(const TCHAR* Name, const FString& Value)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(*Value, ECVF_SetByGameSetting);
		}
	}

	FString Flag(bool bOn)
	{
		return bOn ? TEXT("1") : TEXT("0");
	}
}

UVoxelUserSettings& UVoxelUserSettings::Get()
{
	// Config/DefaultEngine.ini names this class as the engine's GameUserSettingsClassName.
	return *CastChecked<UVoxelUserSettings>(GEngine->GetGameUserSettings());
}

void UVoxelUserSettings::ChangeOptions(TFunctionRef<void(FVoxelGameOptions&)> Change)
{
	Change(Options);
	ApplyOptions();
}

void UVoxelUserSettings::ApplyOptions() const
{
	SetVariable(TEXT("voxel.Horizon"), Flag(Options.bFarTerrain));
	SetVariable(TEXT("voxel.Horizon.Distance"), FString::FromInt(Options.FarTerrainMeters));
	SetVariable(TEXT("voxel.Horizon.DetailDistance"), FString::FromInt(Options.DetailMeters));
	SetVariable(TEXT("voxel.Horizon.PixelError"), FString::FromInt(Options.FarTerrainPixels));
	SetVariable(TEXT("voxel.Effects.Draw"), Flag(Options.bEffects));
	SetVariable(TEXT("voxel.Hud.LookInfo"), Options.LookInfo);
	if (FAudioDevice* Audio = GEngine ? GEngine->GetMainAudioDeviceRaw() : nullptr)
	{
		Audio->SetTransientPrimaryVolume(Options.Volume);
	}
}

void UVoxelUserSettings::ApplyNonResolutionSettings()
{
	Super::ApplyNonResolutionSettings();
	ApplyOptions();
}

void UVoxelUserSettings::LoadSettings(bool bForceReload)
{
	Super::LoadSettings(bForceReload);
	if (!UVoxelPlaytestSubsystem::IsPlaytestRun())
	{
		return;
	}
	ScalabilityQuality.SetDefaults();
	// The engine already took the saved quality levels before the game started; this puts the defaults in their place.
	Scalability::SetQualityLevels(ScalabilityQuality);
	SetVSyncEnabled(false);
	SetFrameRateLimit(0.f);
	Options = FVoxelGameOptions();
}

void UVoxelUserSettings::SaveSettings()
{
	// The engine saves when the game quits: a playtest's defaults must not replace what the owner picked.
	if (!UVoxelPlaytestSubsystem::IsPlaytestRun())
	{
		Super::SaveSettings();
	}
}

void UVoxelUserSettings::ToggleFullscreen()
{
	// The editor's Play draws in the editor's window, and saving would change the next standalone game's window.
	if (GIsEditor)
	{
		return;
	}
	const bool bWindowed = GetFullscreenMode() == EWindowMode::Windowed;
	SetFullscreenMode(bWindowed ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed);
	ApplySettings(false);
}
