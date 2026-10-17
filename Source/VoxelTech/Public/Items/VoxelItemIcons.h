#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Tasks/Task.h"
#include "UObject/Object.h"
#include "VoxelItemIcons.generated.h"

class FVoxelIconDrawing;
class UTexture2D;
class UVoxelGameplaySubsystem;
struct FVoxelDrawnFrame;

/**
 * Item icons as textures. A background task draws every item's icon from its voxels soon after the game's data
 * arrives (the ones screens ask for first, then the other frames of animated icons); the game thread only turns
 * finished pixels into textures, a few per frame. An animated icon (a torch's flickering flame) keeps one texture
 * that is rewritten in place at the theme's frame rate, so every widget showing it animates with no change of its own.
 */
UCLASS()
class VOXELTECH_API UVoxelItemIcons : public UObject
{
	GENERATED_BODY()

public:
	/** Starts drawing every item's icon with World's gameplay library once it is ready, and animating the animated ones. */
	void Start(UWorld& World);
	/** Stops drawing and animating, as the world ends: waits for the frame being drawn. */
	void Stop();
	/** The item's icon, or null when it has none or is not drawn yet (screens ask again until it is). */
	UTexture2D* Find(const FString& Item);

	virtual void BeginDestroy() override;

private:
	/** Every frame of an animated icon, as they arrive, and the one its texture shows. */
	struct FAnimatedIcon
	{
		FString Item;
		int32 FrameCount = 0;
		TArray<TArray<uint8>> Frames;
		int32 Shown = 0;
	};

	bool Tick(float DeltaTime);
	/** Launches the drawing task once the game's data has arrived. */
	void StartDrawing();
	/** Turns a few finished frames into textures, and reports once everything is drawn. */
	void TakeDrawn();
	void Keep(FVoxelDrawnFrame&& Frame);
	/** Shows each fully drawn animated icon's frame for now. */
	void Animate();

	TWeakObjectPtr<UVoxelGameplaySubsystem> Gameplay;
	/** Each drawn item's icon; null for an item with nothing to draw. */
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Textures;
	/** Items screens asked for before their icon arrived, so each is asked of the drawing once. */
	TSet<FString> Asked;
	TSharedPtr<FVoxelIconDrawing, ESPMode::ThreadSafe> Drawing;
	UE::Tasks::FTask DrawingTask;
	TArray<FAnimatedIcon> Animated;
	/** The longest time the game thread spent on icons in one frame, in milliseconds, until everything was drawn. */
	double LongestSliceMs = 0.0;
	bool bReported = false;
	FTSTicker::FDelegateHandle TickHandle;
};
