#include "UI/VoxelIconsSubsystem.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "UObject/Package.h"

namespace
{
	/** A transient texture of the icon's pixels, with a name of its own: a new object with a taken name would replace the old one. */
	UTexture2D* MakeTexture(const FVoxelIconPixels& Pixels, const FString& Id)
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), FName(*(TEXT("Icon_") + Id.Replace(TEXT(":"), TEXT("_")))));
		UTexture2D* Texture = UTexture2D::CreateTransient(Pixels.Width, Pixels.Height, PF_R8G8B8A8, Name);
		Texture->Filter = TF_Nearest;
		Texture->SRGB = true;
		Texture->NeverStream = true;
		FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, Pixels.Rgba.GetData(), Pixels.Rgba.Num());
		Mip.BulkData.Unlock();
		Texture->UpdateResource();
		return Texture;
	}
}

bool UVoxelIconsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

UTexture2D* UVoxelIconsSubsystem::Icon(const FString& Id)
{
	if (const TObjectPtr<UTexture2D>* Known = Icons.Find(Id))
	{
		return *Known;
	}
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!Core)
	{
		return nullptr;
	}
	const TOptional<FVoxelIconPixels> Pixels = Core->Icon(Id);
	UTexture2D* Texture = Pixels ? MakeTexture(*Pixels, Id) : nullptr;
	// A miss is remembered too: the core is built once, so an unknown ID stays unknown and is not looked up every frame.
	Icons.Add(Id, Texture);
	return Texture;
}
