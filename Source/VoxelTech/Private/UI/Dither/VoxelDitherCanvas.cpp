#include "UI/Dither/VoxelDitherCanvas.h"

#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "UObject/Package.h"

namespace
{
	constexpr uint8 Bayer2[2][2] = { { 0, 2 }, { 3, 1 } };
	constexpr uint8 Bayer4[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
}

FVoxelDitherCanvas::FVoxelDitherCanvas(FIntPoint InSize)
	: Size(FIntPoint(FMath::Max(InSize.X, 1), FMath::Max(InSize.Y, 1)))
{
	Pixels.Init(FColor(0, 0, 0, 0), Size.X * Size.Y);
}

void FVoxelDitherCanvas::Set(int32 X, int32 Y, const FLinearColor& Color, float Opacity)
{
	if (X < 0 || Y < 0 || X >= Size.X || Y >= Size.Y)
	{
		return;
	}
	FColor Pixel = Color.ToFColor(true);
	Pixel.A = static_cast<uint8>(FMath::RoundToInt32(FMath::Clamp(Opacity, 0.f, 1.f) * 255.f));
	Pixels[Y * Size.X + X] = Pixel;
}

bool FVoxelDitherCanvas::On(int32 X, int32 Y, float Level, int32 Matrix)
{
	if (Level <= 0.f)
	{
		return false;
	}
	if (Matrix == 4)
	{
		return (Bayer4[Y & 3][X & 3] + 0.5f) / 16.f < Level;
	}
	const int32 Cell = 4 * Bayer4[Y & 3][X & 3] + Bayer2[(Y >> 2) & 1][(X >> 2) & 1];
	return (Cell + 0.5f) / 64.f < Level;
}

FLinearColor FVoxelDitherCanvas::Mix(const FLinearColor& A, const FLinearColor& B, float T)
{
	const FColor From = A.ToFColor(true);
	const FColor To = B.ToFColor(true);
	auto Channel = [T](uint8 X, uint8 Y) { return static_cast<uint8>(FMath::RoundToInt32(FMath::Lerp<float>(X, Y, T))); };
	return FLinearColor(FColor(Channel(From.R, To.R), Channel(From.G, To.G), Channel(From.B, To.B), 255));
}

UTexture2D* FVoxelDitherCanvas::MakeTexture(const TCHAR* Name) const
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Size.X, Size.Y, PF_B8G8R8A8, MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), Name));
	if (!Texture)
	{
		return nullptr;
	}
	Texture->Filter = TF_Nearest;
	Texture->SRGB = true;
	Texture->NeverStream = true;
	Texture->LODGroup = TEXTUREGROUP_Pixels2D;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	Mip.BulkData.Unlock();
	Texture->UpdateResource();
	return Texture;
}

void FVoxelDitherCanvas::Upload(UTexture2D* Texture) const
{
	if (!Texture || Texture->GetSizeX() != Size.X || Texture->GetSizeY() != Size.Y)
	{
		return;
	}
	// The render thread reads the copy later and frees it when done.
	FColor* Copy = new FColor[Pixels.Num()];
	FMemory::Memcpy(Copy, Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Size.X, Size.Y);
	Texture->UpdateTextureRegions(0, 1, Region, Size.X * sizeof(FColor), sizeof(FColor), reinterpret_cast<uint8*>(Copy),
		[](uint8* Data, const FUpdateTextureRegion2D* Regions)
		{
			delete[] reinterpret_cast<FColor*>(Data);
			delete Regions;
		});
}
