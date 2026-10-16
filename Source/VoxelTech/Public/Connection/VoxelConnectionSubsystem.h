#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "VoxelConnectionSubsystem.generated.h"

/**
 * Owns the game's single SpacetimeDB connection for the lifetime of the game instance.
 * Server address and database name come from [/Script/VoxelTech.VoxelConnectionSubsystem] in DefaultGame.ini.
 */
UCLASS(Config = Game)
class VOXELTECH_API UVoxelConnectionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** The live connection. Gameplay code reads tables and calls reducers through it. */
	UDbConnection* GetConnection() const { return Connection; }

	/**
	 * True once the first subscription has filled the local copy of the tables: every table, but of the sections
	 * only those players edited. The terrain receives the land near the player itself (UVoxelSectionCells).
	 */
	bool AreTablesReady() const { return bTablesReady; }

	/** Why the last connection attempt failed or dropped, or why the server refused the tables; empty while connected or still trying. */
	const FText& GetProblem() const { return Problem; }

	/** Fires once, when the tables are first ready. Check AreTablesReady() first: it does not fire again for late listeners. */
	FSimpleMulticastDelegate OnTablesReady;

private:
	bool TickConnection(float DeltaTime);

	UPROPERTY(Config)
	FString ServerUri;

	UPROPERTY(Config)
	FString DatabaseName;

	UPROPERTY()
	TObjectPtr<UDbConnection> Connection;

	bool bTablesReady = false;
	FText Problem;

	UFUNCTION()
	void HandleConnect(UDbConnection* InConnection, FSpacetimeDBIdentity Identity, const FString& Token);

	UFUNCTION()
	void HandleConnectError(const FString& Error);

	UFUNCTION()
	void HandleDisconnect(UDbConnection* InConnection, const FString& Error);

	UFUNCTION()
	void HandleSubscriptionApplied(FSubscriptionEventContext Context);

	UFUNCTION()
	void HandleSubscriptionError(FErrorContext Context);
};
