#include "Liquids/VoxelLiquidContact.h"

#include "Camera/PlayerCameraManager.h"
#include "Effects/VoxelEffectsSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"

namespace
{
	struct FContact
	{
		uint16 Number;
		const FVoxelFluid* Fluid;
		FVector Surface;
	};

	bool IsNearCamera(const UWorld& World, const FVector& Feet)
	{
		const APlayerController* Player = World.GetFirstPlayerController();
		if (!Player || !Player->PlayerCameraManager) { return false; }
		return FVector::DistSquared(Feet, Player->PlayerCameraManager->GetCameraLocation()) < FMath::Square(3200.0);
	}

	bool CanSample(const UWorld& World, const FVoxelTerrainCore* Core, const FVector& Feet, double Moved)
	{
		return Core && Moved >= 0.001 && IsNearCamera(World, Feet);
	}

	bool ShouldEmit(const FVoxelFluid& Fluid, bool bEntered, double Distance, float Elapsed)
	{
		return Elapsed >= Fluid.Interval && (bEntered || Distance >= Fluid.Spacing);
	}

	double HeightInTriangle(const float* H, double X, double Z)
	{
		if (X > Z) { return H[0] + (H[2] - H[0]) * X + (H[3] - H[2]) * Z; }
		return H[0] + (H[3] - H[1]) * X + (H[1] - H[0]) * Z;
	}

	double SurfaceHeight(const UVoxelTerrainSubsystem& Terrain, const FVoxelTerrainCore& Core, const FIntVector& Block, const FVector& Point)
	{
		uint16 Cells[18];
		for (int32 Index = 0; Index < 18; ++Index)
		{
			Cells[Index] = Terrain.BlockAt(Block + FIntVector(Index % 3 - 1, Index / 9, Index / 3 % 3 - 1));
		}
		float Corners[4];
		Core.FluidHeights(Cells, Block, Corners);
		return Block.Y + HeightInTriangle(Corners, Point.X - Block.X, Point.Z - Block.Z);
	}

	TOptional<FContact> AtCell(const UVoxelTerrainSubsystem& Terrain, const FVoxelTerrainCore& Core, const FIntVector& Block,
		const FVector& Point, double Feet, double Head)
	{
		const uint16 Number = Terrain.BlockAt(Block);
		const FVoxelFluid* Fluid = Core.Fluid(Number);
		if (!Fluid || !Fluid->bContact) { return {}; }
		if (Terrain.BlockAt(Block + FIntVector(0, 1, 0)) != 0) { return {}; }
		const double Height = SurfaceHeight(Terrain, Core, Block, Point);
		if (Height < Feet - 0.04 || Height > Head) { return {}; }
		return FContact{Number, Fluid, FVector(Point.X, Height, Point.Z)};
	}

	TOptional<FContact> AtColumn(const UVoxelTerrainSubsystem& Terrain, const FVoxelTerrainCore& Core, const FVector& Point, double Feet, double Head)
	{
		for (int32 Y = FMath::FloorToInt(Feet) - 1; Y <= FMath::FloorToInt(Head); ++Y)
		{
			const FIntVector Block(FMath::FloorToInt(Point.X), Y, FMath::FloorToInt(Point.Z));
			const TOptional<FContact> Contact = AtCell(Terrain, Core, Block, Point, Feet, Head);
			if (Contact) { return Contact; }
		}
		return {};
	}

	TOptional<FContact> FindContact(const UVoxelTerrainSubsystem& Terrain, const FVoxelTerrainCore& Core, const FVector& Feet, float Width, float Height)
	{
		const double Radius = Width * 0.45;
		const FVector Offsets[] = {FVector::ZeroVector, FVector(Radius, 0, 0), FVector(-Radius, 0, 0), FVector(0, 0, Radius), FVector(0, 0, -Radius)};
		for (const FVector& Offset : Offsets)
		{
			const TOptional<FContact> Contact = AtColumn(Terrain, Core, Feet + Offset, Feet.Y, Feet.Y + Height);
			if (Contact) { return Contact; }
		}
		return {};
	}
}

bool FVoxelLiquidContact::Track(const FVoxelTerrainCore* Core, double Moved, float Seconds)
{
	if (!bStarted || PreviousCore != Core || Moved > 3.0 || Seconds > 0.25f)
	{
		bStarted = true;
		PreviousCore = Core;
		Family = 0;
		Distance = 0;
		Elapsed = 0;
		return false;
	}
	return true;
}

void FVoxelLiquidContact::Update(UWorld& World, const FVector& FeetCm, float Width, float Height, float Seconds)
{
	const UVoxelTerrainSubsystem* Terrain = World.GetSubsystem<UVoxelTerrainSubsystem>();
	const FVoxelTerrainCore* Core = Terrain->GetCore().Get();
	const double Moved = FVector::Distance(PreviousFeet, FeetCm) / FVoxelTerrainCore::BlockSize;
	PreviousFeet = FeetCm;
	if (!Track(Core, Moved, Seconds)) { return; }
	Elapsed += Seconds;
	if (!CanSample(World, Core, FeetCm, Moved)) { return; }
	const TOptional<FContact> Contact = FindContact(*Terrain, *Core, FVoxelMotion::FromUnreal(FeetCm), Width, Height);
	if (!Contact) { Family = 0; Distance = 0; return; }
	Distance += Moved;
	const bool bEntered = Family != Contact->Fluid->Family;
	Family = Contact->Fluid->Family;
	if (!ShouldEmit(*Contact->Fluid, bEntered, Distance, Elapsed)) { return; }
	if (World.GetSubsystem<UVoxelEffectsSubsystem>()->FluidContact(Contact->Number, Contact->Surface))
	{
		Distance = 0;
		Elapsed = 0;
	}
}
