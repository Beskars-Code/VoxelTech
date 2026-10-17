#include "VoxelShelterMap.h"

#include "Engine/Texture2D.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"

namespace
{
	/** Columns read per frame. */
	constexpr int32 ColumnsPerFrame = 384;
	/** A new pass starts after this many seconds, or once the camera is this many blocks from the map's center. */
	constexpr double PassSeconds = 1.5;
	constexpr int32 MoveBlocks = 4;

	FIntPoint CameraBlock(const FVector& Camera)
	{
		return FIntPoint(FMath::FloorToInt32(Camera.X / FVoxelTerrainCore::BlockSize), FMath::FloorToInt32(Camera.Y / FVoxelTerrainCore::BlockSize));
	}
}

UTexture2D* FVoxelShelterMap::MakeTexture(UObject* Outer)
{
	UTexture2D* Texture = UTexture2D::CreateTransient(Side, Side, PF_R32_FLOAT, TEXT("WeatherShelter"));
	Texture->SRGB = false;
	Texture->Filter = TF_Nearest;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->Rename(nullptr, Outer);
	Texture->UpdateResource();
	return Texture;
}

FVoxelShelterMap::FVoxelShelterMap(UTexture2D* InTexture)
	: Texture(InTexture)
{
	Heights.Init(0.f, Side * Side);
}

void FVoxelShelterMap::Update(const UVoxelTerrainSubsystem& Terrain, const FVector& Camera)
{
	if (Next == INDEX_NONE && !StartPass(Camera)) { return; }
	ReadColumns(Terrain);
}

bool FVoxelShelterMap::StartPass(const FVector& Camera)
{
	const FIntPoint Here = CameraBlock(Camera);
	const FIntPoint Away = Here - (ShownCorner + FIntPoint(Side / 2, Side / 2));
	const bool bMoved = FMath::Max(FMath::Abs(Away.X), FMath::Abs(Away.Y)) >= MoveBlocks;
	const double Now = FPlatformTime::Seconds();
	if (bShown && !bMoved && Now - PassStarted < PassSeconds) { return false; }
	Corner = Here - FIntPoint(Side / 2, Side / 2);
	Next = 0;
	PassStarted = Now;
	return true;
}

void FVoxelShelterMap::ReadColumns(const UVoxelTerrainSubsystem& Terrain)
{
	const int32 Last = FMath::Min(Next + ColumnsPerFrame, Side * Side);
	for (; Next < Last; ++Next)
	{
		// Rain stops on whatever is highest: a roof, leaves, or the water's surface.
		const TOptional<FVoxelColumnSurface> Column = Terrain.SampleColumn(Corner.X + Next % Side, Corner.Y + Next / Side);
		Heights[Next] = Column ? FMath::Max(Column->SolidHeight, Column->LiquidHeight) * FVoxelTerrainCore::BlockSize : 0.f;
	}
	if (Next < Side * Side) { return; }
	Next = INDEX_NONE;
	ShownCorner = Corner;
	bShown = true;
	Upload();
}

FVector4f FVoxelShelterMap::Area(const FVector& Camera) const
{
	const double Block = FVoxelTerrainCore::BlockSize;
	return FVector4f(ShownCorner.X * Block - Camera.X, ShownCorner.Y * Block - Camera.Y, Side * Block, 0.f);
}

void FVoxelShelterMap::Upload()
{
	UTexture2D* Target = Texture.Get();
	if (!Target) { return; }
	float* Copy = new float[Side * Side];
	FMemory::Memcpy(Copy, Heights.GetData(), sizeof(float) * Side * Side);
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Side, Side);
	Target->UpdateTextureRegions(0, 1, Region, Side * sizeof(float), sizeof(float), reinterpret_cast<uint8*>(Copy),
		[](uint8* Data, const FUpdateTextureRegion2D* Regions)
		{
			delete[] reinterpret_cast<float*>(Data);
			delete Regions;
		});
}
