#include "Items/VoxelIconDrawing.h"

#include "Gameplay/VoxelGameplayCore.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"

FVoxelIconDrawing::FVoxelIconDrawing(TSharedRef<const FVoxelGameplayCore> InCore, int32 InSize, int32 InAnimatedFrames)
	: Core(MoveTemp(InCore)), Size(InSize), AnimatedFrames(InAnimatedFrames), Items(Core->ItemIds())
{
}

void FVoxelIconDrawing::Run()
{
	const double Started = FPlatformTime::Seconds();
	DrawOtherFrames(DrawFirstFrames());
	if (!bCancelled)
	{
		FScopeLock Guard(&Lock);
		Milliseconds = (FPlatformTime::Seconds() - Started) * 1000.0;
	}
}

TMap<FString, int32> FVoxelIconDrawing::DrawFirstFrames()
{
	TMap<FString, int32> Animated;
	FString Item;
	while (!bCancelled && NextItem(Item))
	{
		const int32 FrameCount = Core->ItemIconFrames(Item, AnimatedFrames);
		Finish({Item, 0, FrameCount, FrameCount > 0 ? Core->DrawItemIcon(Item, Size, 0, FrameCount) : TArray<uint8>()});
		if (FrameCount > 1)
		{
			Animated.Add(Item, FrameCount);
		}
	}
	return Animated;
}

void FVoxelIconDrawing::DrawOtherFrames(const TMap<FString, int32>& Animated)
{
	for (const TPair<FString, int32>& Icon : Animated)
	{
		for (int32 Frame = 1; Frame < Icon.Value && !bCancelled; ++Frame)
		{
			Finish({Icon.Key, Frame, Icon.Value, Core->DrawItemIcon(Icon.Key, Size, Frame, Icon.Value)});
		}
	}
}

bool FVoxelIconDrawing::NextItem(FString& OutItem)
{
	FScopeLock Guard(&Lock);
	while (!Asked.IsEmpty() || NextIndex < Items.Num())
	{
		OutItem = Asked.IsEmpty() ? Items[NextIndex++] : Asked.Pop();
		bool bAlreadyDrawn = false;
		Drawn.Add(OutItem, &bAlreadyDrawn);
		if (!bAlreadyDrawn)
		{
			return true;
		}
	}
	return false;
}

void FVoxelIconDrawing::Finish(FVoxelDrawnFrame&& Frame)
{
	FScopeLock Guard(&Lock);
	Finished.Add(MoveTemp(Frame));
}

void FVoxelIconDrawing::Ask(const FString& Item)
{
	FScopeLock Guard(&Lock);
	Asked.Add(Item);
}

TArray<FVoxelDrawnFrame> FVoxelIconDrawing::Take(int32 Most)
{
	FScopeLock Guard(&Lock);
	const int32 Count = FMath::Min(Most, Finished.Num());
	TArray<FVoxelDrawnFrame> Taken;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Taken.Add(MoveTemp(Finished[Index]));
	}
	Finished.RemoveAt(0, Count);
	return Taken;
}

double FVoxelIconDrawing::DrawMilliseconds() const
{
	FScopeLock Guard(&Lock);
	return Milliseconds;
}
