#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class ULocalPlayer;
class UWorld;

/**
 * The minimap, for the HUD's top-right corner: the land around the player from above (UVoxelMapSubsystem), north up
 * with an "N" at the top edge, in a square glass frame whose glass shows where no land is loaded. The player is an
 * arrow in the middle turned the way the camera looks; other online players show as their heads where the server
 * last saw them.
 */
class VOXELTECH_API SVoxelMinimap : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelMinimap) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_ARGUMENT(TWeakObjectPtr<ULocalPlayer>, Player)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
