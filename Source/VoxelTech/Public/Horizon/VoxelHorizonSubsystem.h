#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "Horizon/VoxelHorizonCore.h"
#include "VoxelHorizonSubsystem.generated.h"

class AVoxelHorizonActor;
class FVoxelHorizonCache;
class FVoxelHorizonHandOff;
class FVoxelHorizonTiles;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UTexture2D;
struct FVoxelHorizonSelection;

/**
 * Far terrain, after the Minecraft mod Voxy: the world generator's land as cubes of cells, coarser with distance, drawn
 * past near terrain out to the horizon in one draw per material (crates/horizon, Horizon/Tiles, Horizon/Rendering).
 * This subsystem starts it for the home world's seed, follows the sections players edit, and hands near terrain off
 * at its radius (FVoxelHorizonHandOff, Horizon/HandOff): near chunks stay drawn until the far tiles replacing them are
 * ready, and far terrain is cut where near chunks draw.
 */
UCLASS()
class VOXELTECH_API UVoxelHorizonSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bActive && !IsTemplate(); }
	/** Whether far terrain draws everywhere it reaches, at least coarsely. */
	bool IsReady() const;
	void LogWorkStats() const;
	/** How far far terrain reaches, in meters, for the distance fog; zero when no haze is needed. */
	double GetFogRange() const;
	/** The blocks (x, z) where what far terrain draws changed since the last call (FVoxelHorizonTiles::TakeDrawnChanges). */
	TArray<FIntRect> TakeDrawnChanges();
	/** The drawn far tiles reaching into a rectangle of blocks, coarse ones first, with their cells' tops
	 *  (FVoxelHorizonTiles::ReadDrawnTops). */
	void ReadDrawnTops(const FIntRect& Blocks, TFunctionRef<void(const FVoxelHorizonTileKey&, TConstArrayView<uint16>)> Visit) const;
	/** The planet far terrain is drawn bent around, in blocks: its radius and how far from the camera it stays flat;
	 *  zeros while far terrain is off. */
	FVector2D GetPlanet() const;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;

private:
	void Start();
	bool CanStart() const;
	void BuildGenerator(uint64 Seed);
	/** Takes the generator built for Seed, or drops it when the world's seed changed meanwhile. */
	void FinishStart(TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Built, const FString& Error, uint64 Seed);
	bool CreateMaterials();
	UMaterialInstanceDynamic* CreateTerrainMaterial(UMaterialInterface* Material);
	bool MaterialsReady() const;
	void Stop();
	/** Chooses far terrain again when the camera moved or tiles came in, at most every ReselectSeconds. */
	void SelectWhenDue(const FVector& Camera, const FRotator& Rotation, double Now);
	/** Logs once when far terrain first draws everywhere it reaches, and once when it first draws as finely as wanted. */
	void AnnounceReady();
	/** Writes the tiles' state on screen while voxel.Horizon.Stats is on. */
	void ShowStatsOnScreen() const;
	/** Far tiles built at once: voxel.Horizon.Workers, or half the logical cores. */
	int32 WorkerCount() const;
	void Select(const FVector& Camera, const FRotator& Rotation);
	FVoxelHorizonSelection MakeSelection(const FVector& Camera, const FRotator& Rotation) const;
	/** Where near terrain hands over to far terrain, in centimeters: the Detail distance, or everything under rock. */
	double DetailRadius() const;
	/** The Detail distance (voxel.Horizon.DetailDistance), in centimeters: also how far the planet stays flat. */
	double DetailDistance() const;
	/** Whether a setting the last selection used has changed since. */
	bool SettingsChanged() const;
	/** How many pixels a far cell may cover before its tile splits (voxel.Horizon.PixelError, the Far terrain detail row). */
	double PixelErrorShown() const;
	double RequestedRange() const;
	void Unbind();
	bool IsEditedSection(const FSectionType& Row) const;
	void Remember(const FSectionType& Row);

	UFUNCTION()
	void Inserted(const FEventContext& Context, const FSectionType& Row);
	UFUNCTION()
	void Updated(const FEventContext& Context, const FSectionType& OldRow, const FSectionType& Row);
	UFUNCTION()
	void Deleted(const FEventContext& Context, const FSectionType& Row);
	/** A new seed for this world: drops every far tile of the old one and builds the generator again. */
	UFUNCTION()
	void WorldUpdated(const FEventContext& Context, const FWorldType& OldRow, const FWorldType& NewRow);

	TSharedPtr<FVoxelHorizonCore, ESPMode::ThreadSafe> Core;
	TSharedPtr<FVoxelHorizonCache, ESPMode::ThreadSafe> Cache;
	TSharedPtr<FVoxelHorizonTiles> Tiles;
	/** Near terrain's hand-off with far terrain; made with the materials, over the Parameters and Coverage below. */
	TSharedPtr<FVoxelHorizonHandOff> NearHandOff;
	/** Edited sections that arrive before the generator is ready, handed to the tiles then. */
	TArray<FVoxelHorizonEditedSectionRef> PendingEdits;
	uint32 WorldId = 0;
	/** The seed the latest generator build started for; a build for any other seed is stale. */
	uint64 WorldSeed = 0;
	bool bActive = false;
	/** Far terrain is off and near terrain draws everything it has. */
	bool bStopped = false;
	bool bAnnouncedReady = false;
	bool bAnnouncedComplete = false;
	double StartTime = 0;
	double NextSelection = 0;
	/** When a selection may next run only because new tiles came in (RefineSeconds). */
	double NextRefine = 0;
	FVector LastCamera = FVector(MAX_dbl);
	/** The Detail distance (centimeters), requested reach (meters) and pixel error the last selection used. */
	double LastDetail = -1;
	double LastRange = -1;
	double LastPixelError = -1;
	/** How far far terrain reached at the last selection, in meters (FVoxelHorizonCore::Reach); below zero before the first. */
	double CurrentReach = -1;
	FDelegateHandle TablesHandle;

	UPROPERTY()
	TObjectPtr<AVoxelHorizonActor> Actor;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> SolidMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> WaterMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialParameterCollection> Parameters;
	UPROPERTY()
	TObjectPtr<UTexture2D> Coverage;
};
