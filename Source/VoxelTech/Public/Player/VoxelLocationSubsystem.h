#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/PlayerLocationType.g.h"
#include "VoxelLocationSubsystem.generated.h"

/**
 * Where the server says the local player is: the location saved when they
 * left (they come back there) and every move the server makes, such as
 * `/tp`. The character arrives there once the ground has loaded, and sends
 * back the count of moves it applied with each position report, so the
 * server ignores a report from before a move.
 */
UCLASS()
class VOXELTECH_API UVoxelLocationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Whether the server's tables arrived, so no saved location means a new player. */
	bool IsReady() const { return bReady; }

	/** The saved or moved-to location in a world (feet, in blocks: x east, y up, z south); unset for a new player. */
	TOptional<FVector> GetLocation(uint32 WorldId) const;

	/** How many times the server moved the local player. */
	uint32 GetMoves() const { return Location ? Location->Moves : 0; }

	/** Fires when the server moved the local player. */
	FSimpleMulticastDelegate OnMoved;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	void Take(const FPlayerLocationType& Row);

	UFUNCTION()
	void HandleInsert(const FEventContext& Context, const FPlayerLocationType& NewRow);

	UFUNCTION()
	void HandleUpdate(const FEventContext& Context, const FPlayerLocationType& OldRow, const FPlayerLocationType& NewRow);

	FSpacetimeDBIdentity Me;
	TOptional<FPlayerLocationType> Location;
	bool bReady = false;
	FDelegateHandle TablesReadyHandle;
};
