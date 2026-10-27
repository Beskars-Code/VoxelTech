#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "VoxelUserSettings.generated.h"

/** The game's own options, saved beside Unreal's graphics settings. */
USTRUCT()
struct FVoxelGameOptions
{
	GENERATED_BODY()

	/** The camera's horizontal field of view, in degrees. */
	UPROPERTY()
	float FieldOfView = 90.f;

	/** Multiplies how far the view turns for a mouse move. */
	UPROPERTY()
	float MouseSensitivity = 1.f;

	/** Moving the mouse forward looks down. */
	UPROPERTY()
	bool bInvertMouse = false;

	/** The whole game's volume, 0 to 1. */
	UPROPERTY()
	float Volume = 1.f;

	/** Whether the far terrain (the horizon) draws: voxel.Horizon. */
	UPROPERTY()
	bool bFarTerrain = true;

	/** How far the far terrain reaches, in meters, 0 for the whole world: voxel.Horizon.Distance. */
	UPROPERTY()
	int32 FarTerrainMeters = 8000;

	/** How far detailed terrain draws, in meters, before the far terrain takes over: voxel.Horizon.DetailDistance.
	 *  Shadows and full lighting end there; nearer is faster. */
	UPROPERTY()
	int32 DetailMeters = 384;

	/** How fine the far terrain draws: the pixels of a 1080p screen a far cell may cover before it splits
	 *  (voxel.Horizon.PixelError), 4 Low, 2 Normal, 1 High. At 2 no far cell is wider than 2 pixels, so far grass stays
	 *  blocks rather than flat squares; finer builds more tiles (about 4 times as many for half the pixels) and takes
	 *  longer to fill in after arriving somewhere, so High suits the shorter reaches. */
	UPROPERTY()
	int32 FarTerrainPixels = 2;

	/** Whether visual effects draw (a torch's fire, falling leaves, debris): voxel.Effects.Draw. */
	UPROPERTY()
	bool bEffects = true;

	UPROPERTY()
	bool bShowHud = true;

	/** What the look-at panel shows, "debug", "friendly" or "off": voxel.Hud.LookInfo. */
	UPROPERTY()
	FString LookInfo = TEXT("debug");
};

/**
 * The player's settings, saved on this computer (GameUserSettings.ini): Unreal's graphics settings (window,
 * resolution, frame limit, quality) and the game's options. Applying the options sets the console variables and the
 * volume they stand for; the character reads the field of view and the mouse options itself. Unreal applies the
 * saved settings when the game starts. A playtest run uses the default quality, no frame limit and the default
 * options, and saves nothing, so its captures and frame times compare between runs whatever the owner picked.
 */
UCLASS()
class VOXELTECH_API UVoxelUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	static UVoxelUserSettings& Get();

	const FVoxelGameOptions& GetOptions() const { return Options; }

	/** Changes the game's options and applies them at once; SaveSettings keeps them. */
	void ChangeOptions(TFunctionRef<void(FVoxelGameOptions&)> Change);

	/** Sets the console variables and the volume the options stand for. */
	void ApplyOptions() const;
	/** Switches between a borderless full-screen window and a window (F11), and saves it. */
	void ToggleFullscreen();

	virtual void ApplyNonResolutionSettings() override;
	virtual void LoadSettings(bool bForceReload = false) override;
	virtual void SaveSettings() override;

private:
	UPROPERTY(Config)
	FVoxelGameOptions Options;
};
