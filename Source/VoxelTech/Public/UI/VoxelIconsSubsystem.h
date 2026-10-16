#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelIconsSubsystem.generated.h"

class UTexture2D;

/**
 * Textures of the pixel-art icons in definitions/icons (a heart for health, a sun for clear
 * weather), for widgets to draw. Each is made once from the gameplay core's pixels: transient,
 * with nearest filtering so pixels stay sharp at any size, and no mips.
 */
UCLASS()
class VOXELTECH_API UVoxelIconsSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The icon's texture by ID (such as "voxeltech:heart"); null for an unknown ID or before the definitions arrived. */
	UTexture2D* Icon(const FString& Id);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** Every ID asked for once the definitions arrived: its texture, or null for an ID they do not have. */
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Icons;
};
