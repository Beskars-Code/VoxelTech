#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include <atomic>

class FVoxelGameplayCore;

/** One drawn frame of an item's icon: Size by Size RGBA8. FrameCount is 0 for an item with nothing to draw. */
struct FVoxelDrawnFrame
{
	FString Item;
	int32 Frame = 0;
	int32 FrameCount = 0;
	TArray<uint8> Pixels;
};

/**
 * The work of drawing item icons off the game thread. Run (on a background task) draws the first frame of every
 * item, the ones asked for first, then the other frames of animated icons. The game thread asks and takes finished
 * frames meanwhile. It holds the gameplay core, so the core outlives the drawing; the core's calls only read.
 */
class FVoxelIconDrawing
{
public:
	FVoxelIconDrawing(TSharedRef<const FVoxelGameplayCore> InCore, int32 InSize, int32 InAnimatedFrames);

	/** Draws everything, until done or cancelled. */
	void Run();
	/** Draws this item's icon before the others not drawn yet. */
	void Ask(const FString& Item);
	/** Up to Most finished frames, in the order drawn. */
	TArray<FVoxelDrawnFrame> Take(int32 Most);
	/** Run stops after the frame it is drawing. */
	void Cancel() { bCancelled = true; }
	/** How long Run took to draw everything, in milliseconds; 0 until it has. */
	double DrawMilliseconds() const;

private:
	/** Draws every item's first frame and returns the frame count of each animated one. */
	TMap<FString, int32> DrawFirstFrames();
	void DrawOtherFrames(const TMap<FString, int32>& Animated);
	/** The next item to draw, those asked for first; false once every one is drawn. */
	bool NextItem(FString& OutItem);
	void Finish(FVoxelDrawnFrame&& Frame);

	const TSharedRef<const FVoxelGameplayCore> Core;
	const int32 Size;
	const int32 AnimatedFrames;
	/** Every item, and the next one to draw; only Run reads them after the start. */
	TArray<FString> Items;
	int32 NextIndex = 0;
	TSet<FString> Drawn;
	std::atomic<bool> bCancelled = false;

	mutable FCriticalSection Lock;
	/** Guarded by Lock: items asked for, finished frames not taken yet, and how long drawing everything took. */
	TArray<FString> Asked;
	TArray<FVoxelDrawnFrame> Finished;
	double Milliseconds = 0.0;
};
