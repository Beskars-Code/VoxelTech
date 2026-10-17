#include "VoxelWeatherMap.h"

#include "Async/Async.h"
#include "Engine/TextureRenderTarget2D.h"
#include "RenderingThread.h"
#include "Sky/VoxelSkyCore.h"
#include "Terrain/VoxelTerrainCore.h"
#include "TextureResource.h"

namespace
{
	/** Seconds between samplings. */
	constexpr double Interval = 0.5;
	/** Wind speed at full red, in km/h. */
	constexpr float FullWind = 100.f;
	/** Cells kept beyond the map's own, so walking back and forth does not recompute them. */
	constexpr int32 KeptCells = FVoxelWeatherMap::Side * FVoxelWeatherMap::Side * 3;
	/** Ground gets wet quickly (share of the way per sampling) and dries slowly (wetness lost per sampling, about two minutes from soaked). */
	constexpr float WetShare = 0.25f;
	constexpr float DryStep = 0.004f;

	int32 FloorDiv(double Value, int32 Divisor) { return FMath::FloorToInt32(Value / Divisor); }
	uint8 Byte(float Value) { return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value * 255.f), 0, 255)); }
}

struct FVoxelWeatherMap::FJob
{
	/** What one cell keeps between samplings. */
	struct FCell
	{
		FVoxelWeatherPlace Place;
		float Wetness = 0.f;
	};

	/** A finished sampling, until uploaded. */
	struct FResult
	{
		FIntPoint Corner;
		TArray<FColor> Texels;
		float MostWet = 0.f;
	};

	std::atomic<bool> bBusy{false};
	FCriticalSection Lock;
	TOptional<FResult> Result;
	/** Only the worker touches the cells. */
	TMap<FIntPoint, FCell> Cells;

	void Run(const FVoxelWeatherCore& Core, const FIntPoint& Corner, const FVoxelWeatherOverrides& Overrides, double Time)
	{
		FResult Done{Corner, {}, 0.f};
		Done.Texels.SetNumUninitialized(Side * Side);
		for (int32 Index = 0; Index < Side * Side; ++Index)
		{
			FCell& Cell = Sample(Core, Corner + FIntPoint(Index % Side, Index / Side), Overrides, Time, Done.Texels[Index]);
			Done.MostWet = FMath::Max(Done.MostWet, Cell.Wetness);
		}
		ForgetFarCells(Corner);
		FScopeLock Locked(&Lock);
		Result = MoveTemp(Done);
	}

	/** Samples one cell into its texel: wind strength in red, wetness (wet fast, dry slow) in green. */
	FCell& Sample(const FVoxelWeatherCore& Core, const FIntPoint& At, const FVoxelWeatherOverrides& Overrides, double Time, FColor& Texel)
	{
		const double X = (At.X + 0.5) * CellBlocks, Z = (At.Y + 0.5) * CellBlocks;
		FCell* Cell = Cells.Find(At);
		if (!Cell) { Cell = &Cells.Add(At, FCell{Core.Place(X, Z), 0.f}); }
		const FVoxelWeatherSample Weather = Core.Sample(Cell->Place, X, Z, Time, Overrides);
		Cell->Wetness = Weather.Wetness > Cell->Wetness
			? FMath::Lerp(Cell->Wetness, Weather.Wetness, WetShare)
			: FMath::Max(Weather.Wetness, Cell->Wetness - DryStep);
		Texel = FColor(Byte(Weather.Wind.Size() / FullWind), Byte(Cell->Wetness), 0, 255);
		return *Cell;
	}

	void ForgetFarCells(const FIntPoint& Corner)
	{
		if (Cells.Num() <= KeptCells) { return; }
		const FIntPoint Center = Corner + FIntPoint(Side / 2, Side / 2);
		for (auto It = Cells.CreateIterator(); It; ++It)
		{
			const FIntPoint Away = It.Key() - Center;
			if (FMath::Max(FMath::Abs(Away.X), FMath::Abs(Away.Y)) > Side) { It.RemoveCurrent(); }
		}
	}
};

FVoxelWeatherMap::FVoxelWeatherMap(TSharedRef<const FVoxelWeatherCore, ESPMode::ThreadSafe> InCore, UTextureRenderTarget2D* InTarget)
	: Core(MoveTemp(InCore)), Target(InTarget), Job(MakeShared<FJob, ESPMode::ThreadSafe>())
{
	InTarget->UpdateResourceImmediate(true);
}

FVoxelWeatherMap::~FVoxelWeatherMap() = default;

void FVoxelWeatherMap::Update(const FVector& Camera, const FVoxelWeatherOverrides& Overrides)
{
	TOptional<FJob::FResult> Finished;
	{
		FScopeLock Locked(&Job->Lock);
		Finished = MoveTemp(Job->Result);
		Job->Result.Reset();
	}
	if (Finished)
	{
		ShownCorner = Finished->Corner;
		MostWet = Finished->MostWet;
		Upload(MoveTemp(Finished->Texels));
		Job->bBusy = false;
	}
	const double Now = FVoxelSkyCore::UtcNow();
	if (Job->bBusy || Now - LastStart < Interval) { return; }
	const double Block = FVoxelTerrainCore::BlockSize;
	const FIntPoint Corner(FloorDiv(Camera.X / Block, CellBlocks) - Side / 2, FloorDiv(Camera.Y / Block, CellBlocks) - Side / 2);
	LastStart = Now;
	Job->bBusy = true;
	Async(EAsyncExecution::ThreadPool, [Core = Core, Job = Job, Corner, Overrides, Now]() { Job->Run(*Core, Corner, Overrides, Now); });
}

FVector3f FVoxelWeatherMap::Area() const
{
	const float Cell = CellBlocks * FVoxelTerrainCore::BlockSize;
	return FVector3f(ShownCorner.X * Cell, ShownCorner.Y * Cell, Side * Cell);
}

void FVoxelWeatherMap::Upload(TArray<FColor> Texels)
{
	UTextureRenderTarget2D* Map = Target.Get();
	FTextureRenderTargetResource* Resource = Map ? Map->GameThread_GetRenderTargetResource() : nullptr;
	if (!Resource) { return; }
	ENQUEUE_RENDER_COMMAND(VoxelWeatherMapUpload)([Resource, Texels = MoveTemp(Texels)](FRHICommandListImmediate& Commands)
	{
		FRHITexture* Texture = Resource->GetRenderTargetTexture();
		if (!Texture) { return; }
		const FUpdateTextureRegion2D Region(0, 0, 0, 0, Side, Side);
		Commands.UpdateTexture2D(Texture, 0, Region, Side * sizeof(FColor), reinterpret_cast<const uint8*>(Texels.GetData()));
	});
}
