#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UVoxelItemsSubsystem;

/**
 * Why the server refused the player's last request (backpack full, the chest is full), one short red line that
 * takes no width of its own: it wraps at the width of what it sits over instead of widening it. Empty once a request
 * went through.
 */
class VOXELTECH_API SVoxelRefusal : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelRefusal) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UVoxelItemsSubsystem>, Items)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
