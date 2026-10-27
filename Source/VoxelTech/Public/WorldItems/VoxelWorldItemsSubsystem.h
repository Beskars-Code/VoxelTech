#pragma once

#include "CoreMinimal.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelWorldItemsSubsystem.generated.h"

class AVoxelWorldItemActor;
class UMaterialInterface;
struct FWorldItemType;

/**
 * Shows the items lying in the player's world (the server's `world_item` table) near the player, the 64 nearest
 * within 48 blocks, one AVoxelWorldItemActor each: spawned when a row comes near enough, removed when it goes or is picked up,
 * rebuilt when the definitions (the gameplay core) change. Like the creatures, it checks the table a few times a
 * second. The server decides everything: dropping is UVoxelItemsSubsystem::DropFromHotbar, picking up happens on
 * the server as the player moves.
 */
UCLASS()
class VOXELTECH_API UVoxelWorldItemsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** The world_item row of the drawn pile a line from From along Direction (Unreal units) meets first within Reach
	 *  (centimeters), on its drawn shape; unset for none. */
	TOptional<uint64> FindAimed(const FVector& From, const FVector& Direction, double Reach) const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Sync();
	/** Brings the actors in line with the rows of WorldId near Feet (blocks). */
	void SyncNear(const FVoxelGameplayCore& Core, uint32 WorldId, const FVector& Feet);
	void ShowRow(const FWorldItemType& Row, const FVoxelGameplayCore& Core);
	/** Where the local player is, in blocks, once their pawn exists. */
	TOptional<FVector> PlayerPosition() const;
	/** An item's model, built once per gameplay core. */
	const FVoxelPartMesh& ModelOf(const FVoxelGameplayCore& Core, const FString& Item);
	UMaterialInterface* GetMaterial();
	void RemoveActorsExcept(const TSet<uint64>& Kept);

	UPROPERTY()
	TMap<uint64, TObjectPtr<AVoxelWorldItemActor>> Actors;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> Material;

	TMap<FString, FVoxelPartMesh> Models;
	/** The core the models and actors were built from, so a new core rebuilds them. */
	const FVoxelGameplayCore* ModelsCore = nullptr;
	float SinceSync = 0.f;
};
