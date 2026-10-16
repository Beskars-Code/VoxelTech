#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "UObject/Object.h"
#include "VoxelItemIcons.generated.h"

class FVoxelGameplayCore;
class UTexture2D;
class UVoxelGameplaySubsystem;

/**
 * Item icons as textures, drawn from the items' voxels (FVoxelGameplayCore::DrawItemIcon) one frame per game
 * frame, every item soon after the game's data arrives, so screens open with them ready and drawing never
 * stalls a frame. An animated icon (a torch's flickering flame) keeps one texture that is rewritten in place
 * at the theme's frame rate, so every widget showing it animates with no change of its own.
 */
UCLASS()
class VOXELTECH_API UVoxelItemIcons : public UObject
{
	GENERATED_BODY()

public:
	/** Starts drawing every item's icon with World's gameplay library, and animating the animated ones. */
	void Start(UWorld& World);
	/** The item's icon, or null when it has none or is not drawn yet (it is drawn soon after it is asked for). */
	UTexture2D* Find(const FString& Item);

	virtual void BeginDestroy() override;

private:
	/** Every frame of an animated icon, drawn one per game frame, and the one its texture shows. */
	struct FAnimatedIcon
	{
		FString Item;
		int32 FrameCount = 0;
		TArray<TArray<uint8>> Frames;
		int32 Shown = 0;
	};

	bool Tick(float DeltaTime);
	/** Draws one frame: the first frame of an icon not drawn yet, else the next frame of an animated one. */
	void DrawNextFrame(const FVoxelGameplayCore& Core);
	void DrawFirstFrame(const FVoxelGameplayCore& Core, const FString& Item);
	/** Shows each fully drawn animated icon's frame for now. */
	void Animate();

	TWeakObjectPtr<UVoxelGameplaySubsystem> Gameplay;
	/** Each drawn item's icon; null for an item with nothing to draw. */
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Textures;
	/** Items whose icon is still to draw, the last one first. */
	TArray<FString> Wanted;
	bool bWantedAll = false;
	TArray<FAnimatedIcon> Animated;
	FTSTicker::FDelegateHandle TickHandle;
};
