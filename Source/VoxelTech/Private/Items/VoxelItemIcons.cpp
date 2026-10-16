#include "Items/VoxelItemIcons.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "HAL/PlatformTime.h"
#include "UI/VoxelTheme.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelItems, Log, All);

namespace
{
	/** Texels per icon side: two per screen pixel of a 1080p slot, so linear filtering averages them into smooth edges. */
	constexpr int32 IconSize = static_cast<int32>(FVoxelTheme::Px(FVoxelTheme::IconPixels)) * 2;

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

UTexture2D* UVoxelItemIcons::Find(const FString& Item)
{
	if (const TObjectPtr<UTexture2D>* Drawn = Textures.Find(Item))
	{
		return *Drawn;
	}
	Wanted.AddUnique(Item);
	return nullptr;
}

void UVoxelItemIcons::BeginDestroy()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	Super::BeginDestroy();
}

bool UVoxelItemIcons::Tick(float DeltaTime)
{
	const FVoxelGameplayCore* Core = Gameplay.IsValid() ? Gameplay->GetCore() : nullptr;
	if (Core)
	{
		DrawNextFrame(*Core);
	}
	Animate();
	return true;
}

void UVoxelItemIcons::DrawNextFrame(const FVoxelGameplayCore& Core)
{
	if (!bWantedAll)
	{
		// Every other item, after the ones screens already asked for.
		TArray<FString> Others = Core.ItemIds();
		Others.RemoveAll([this](const FString& Item) { return Wanted.Contains(Item); });
		Wanted.Insert(Others, 0);
		bWantedAll = true;
	}
	if (!Wanted.IsEmpty())
	{
		DrawFirstFrame(Core, Wanted.Pop());
		UE_CLOG(Wanted.IsEmpty(), LogVoxelItems, Log, TEXT("Item icons drawn: %d, %d of them animated"), Textures.Num(), Animated.Num());
		return;
	}
	FAnimatedIcon* Unfinished = Animated.FindByPredicate([](const FAnimatedIcon& Icon) { return Icon.Frames.Num() < Icon.FrameCount; });
	if (Unfinished)
	{
		Unfinished->Frames.Add(Core.DrawItemIcon(Unfinished->Item, IconSize, Unfinished->Frames.Num(), Unfinished->FrameCount));
	}
}

void UVoxelItemIcons::DrawFirstFrame(const FVoxelGameplayCore& Core, const FString& Item)
{
	const int32 FrameCount = Core.ItemIconFrames(Item, FVoxelTheme::IconFrames);
	if (FrameCount == 0)
	{
		Textures.Add(Item, nullptr);
		return;
	}
	TArray<uint8> Pixels = Core.DrawItemIcon(Item, IconSize, 0, FrameCount);
	Textures.Add(Item, MakeTexture(Pixels, Item));
	if (FrameCount > 1)
	{
		FAnimatedIcon& Icon = Animated.AddDefaulted_GetRef();
		Icon.Item = Item;
		Icon.FrameCount = FrameCount;
		Icon.Frames.Add(MoveTemp(Pixels));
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
