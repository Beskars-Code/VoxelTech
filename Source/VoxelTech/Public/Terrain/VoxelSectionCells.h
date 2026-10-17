#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "VoxelSectionCells.generated.h"

/** Every chunk column within Radius columns of Center on both axes (chunk x, chunk z). */
struct FVoxelChunkSquare
{
	FIntPoint Center = FIntPoint::ZeroValue;
	int32 Radius = 0;
};

/** The chunk columns (x, z; Max excluded) of a cell whose sections arrived. */
DECLARE_MULTICAST_DELEGATE_OneParam(FVoxelCellReceived, const FIntRect& /*Chunks*/);

/**
 * Receives one world's sections near the player instead of the whole world: one subscription per square cell
 * of 8 by 8 chunk columns. The section table's listeners get a cell's sections as inserts, then OnReceived fires.
 * Ending a cell deletes its sections from the table, except those another subscription holds (the sections
 * players edited, which the connection receives everywhere).
 */
UCLASS()
class VOXELTECH_API UVoxelSectionCells : public UObject
{
	GENERATED_BODY()

public:
	/** Fires each time the sections of a cell have arrived. */
	FSimpleMulticastDelegate OnReceived;
	/** Fires before OnReceived for each cell that arrived, with its chunk columns. */
	FVoxelCellReceived OnCellReceived;

	void Start(UDbConnection* InConnection, uint32 InWorldId);

	/**
	 * Subscribes the cells touching any square that are not subscribed yet or whose subscription failed, nearest a
	 * square's center first, while fewer than 2 wait for the server (later calls subscribe the rest), and ends the
	 * cells more than 8 columns away from every square, so going back and forth does not churn them.
	 */
	void Follow(const TArray<FVoxelChunkSquare>& Squares);

	/** Whether the sections of every column in the square have arrived. Allocates nothing, so callers may ask per column. */
	bool IsReceived(const FVoxelChunkSquare& Square) const;

	/** Ends every cell. */
	void Stop();

private:
	int32 SubscribeMissing(const TArray<FVoxelChunkSquare>& Squares);
	void Subscribe(const FIntPoint& Cell);
	int32 EndCellsOutside(const TSet<FIntPoint>& Kept);
	FString CellQuery(const FIntPoint& Cell) const;
	/** Tells OnCellReceived the cells whose subscription became active since it was last told. */
	void TellArrivedCells();

	UFUNCTION()
	void HandleApplied(FSubscriptionEventContext Context);

	UFUNCTION()
	void HandleError(FErrorContext Context);

	UPROPERTY()
	TObjectPtr<UDbConnection> Connection;

	uint32 WorldId = 0;

	/** Each cell's subscription, by cell (x, z): chunk columns 8x to 8x + 7 by 8z to 8z + 7. */
	UPROPERTY()
	TMap<FIntPoint, TObjectPtr<USubscriptionHandle>> Cells;

	/** The cells OnCellReceived told of, until they end. */
	TSet<FIntPoint> ArrivedCells;
};
