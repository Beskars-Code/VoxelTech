#include "Items/VoxelItemIcons.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "HAL/PlatformTime.h"
#include "Items/VoxelIconDrawing.h"
#include "UI/VoxelTheme.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelItems, Log, All);

namespace
{
	/** Texels per icon side: two per screen pixel of a 1080p slot, so linear filtering averages them into smooth edges. */
	constexpr int32 IconSize = static_cast<int32>(FVoxelTheme::Px(FVoxelTheme::IconPixels)) * 2;
	/** Finished frames the game thread turns into textures per frame: each is a small texture made or rewritten. */
	constexpr int32 FramesPerTick = 4;

	/** A texture of Pixels (IconSize by IconSize RGBA8), filtered linearly, with no mips. Each gets a name of its own. */
	UTexture2D* MakeTexture(const TArray<uint8>& Pixels, const FString& Item)
	{
		const FString Name = TEXT("ItemIcon_") + Item.Replace(TEXT(":"), TEXT("_")).Replace(TEXT("/"), TEXT("_"));
		const FName Unique = MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), FName(*Name));
		UTexture2D* Texture = UTexture2D::CreateTransient(IconSize, IconSize, PF_R8G8B8A8, Unique);
		Texture->Filter = TF_Bilinear;
		Texture->SRGB = true;
		FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
		FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Pixels.GetData(), Pixels.Num());
		Mip.BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}

	/** Rewrites the texture's texels with Pixels on the GPU, in place. */
	void Rewrite(UTexture2D& Texture, const TArray<uint8>& Pixels)
	{
		uint8* Copy = new uint8[Pixels.Num()];
		FMemory::Memcpy(Copy, Pixels.GetData(), Pixels.Num());
		Texture.UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, IconSize, IconSize), IconSize * 4, 4, Copy,
			[](uint8* Data, const FUpdateTextureRegion2D* Regions)
			{
				delete[] Data;
				delete Regions;
			});
	}
}

void UVoxelItemIcons::Start(UWorld& World)
{
	Gameplay = World.GetSubsystem<UVoxelGameplaySubsystem>();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UVoxelItemIcons::Tick));
}

void UVoxelItemIcons::Stop()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
	if (Drawing)
	{
		Drawing->Cancel();
		DrawingTask.Wait();
	}
}

UTexture2D* UVoxelItemIcons::Find(const FString& Item)
{
	if (const TObjectPtr<UTexture2D>* Drawn = Textures.Find(Item))
	{
		return *Drawn;
	}
	bool bAskedBefore = false;
	Asked.Add(Item, &bAskedBefore);
	if (Drawing && !bAskedBefore)
	{
		Drawing->Ask(Item);
	}
	return nullptr;
}

void UVoxelItemIcons::BeginDestroy()
{
	Stop();
	Super::BeginDestroy();
}

bool UVoxelItemIcons::Tick(float DeltaTime)
{
	const double Started = FPlatformTime::Seconds();
	if (!Drawing)
	{
		StartDrawing();
	}
	if (Drawing && !bReported)
	{
		TakeDrawn();
		LongestSliceMs = FMath::Max(LongestSliceMs, (FPlatformTime::Seconds() - Started) * 1000.0);
	}
	Animate();
	return true;
}

void UVoxelItemIcons::StartDrawing()
{
	const TSharedPtr<const FVoxelGameplayCore> Core = Gameplay.IsValid() ? Gameplay->GetSharedCore() : nullptr;
	if (!Core)
	{
		return;
	}
	Drawing = MakeShared<FVoxelIconDrawing, ESPMode::ThreadSafe>(Core.ToSharedRef(), IconSize, FVoxelTheme::IconFrames);
	for (const FString& Item : Asked)
	{
		Drawing->Ask(Item);
	}
	DrawingTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Work = Drawing]() { Work->Run(); }, UE::Tasks::ETaskPriority::BackgroundNormal);
}

void UVoxelItemIcons::TakeDrawn()
{
	// Read before taking: once it is set, every frame is already waiting to be taken.
	const double DrawMs = Drawing->DrawMilliseconds();
	TArray<FVoxelDrawnFrame> Frames = Drawing->Take(FramesPerTick);
	for (FVoxelDrawnFrame& Frame : Frames)
	{
		Keep(MoveTemp(Frame));
	}
	if (DrawMs > 0.0 && Frames.IsEmpty())
	{
		bReported = true;
		UE_LOG(LogVoxelItems, Log, TEXT("Item icons drawn: %d, %d of them animated, in %.0f ms on a background task; longest game-thread slice %.2f ms"),
			Textures.Num(), Animated.Num(), DrawMs, LongestSliceMs);
	}
}

void UVoxelItemIcons::Keep(FVoxelDrawnFrame&& Frame)
{
	if (Frame.Frame > 0)
	{
		FAnimatedIcon* Icon = Animated.FindByPredicate([&Frame](const FAnimatedIcon& Each) { return Each.Item == Frame.Item; });
		Icon->Frames.Add(MoveTemp(Frame.Pixels));
		return;
	}
	Textures.Add(Frame.Item, Frame.FrameCount > 0 ? MakeTexture(Frame.Pixels, Frame.Item) : nullptr);
	if (Frame.FrameCount > 1)
	{
		FAnimatedIcon& Icon = Animated.AddDefaulted_GetRef();
		Icon.Item = Frame.Item;
		Icon.FrameCount = Frame.FrameCount;
		Icon.Frames.Add(MoveTemp(Frame.Pixels));
	}
}

void UVoxelItemIcons::Animate()
{
	const int64 Step = static_cast<int64>(FPlatformTime::Seconds() * FVoxelTheme::IconFramesPerSecond);
	for (FAnimatedIcon& Icon : Animated)
	{
		const int32 Frame = static_cast<int32>(Step % Icon.FrameCount);
		UTexture2D* Texture = Textures.FindRef(Icon.Item);
		if (Icon.Frames.Num() < Icon.FrameCount || Frame == Icon.Shown || !Texture)
		{
			continue;
		}
		Rewrite(*Texture, Icon.Frames[Frame]);
		Icon.Shown = Frame;
	}
}
