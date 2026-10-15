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

private:
	UPROPERTY(Config)
	FString ServerUri;

	UPROPERTY(Config)
	FString DatabaseName;

	UPROPERTY()
	TObjectPtr<UDbConnection> Connection;

	UFUNCTION()
	void HandleConnect(UDbConnection* InConnection, FSpacetimeDBIdentity Identity, const FString& Token);

	UFUNCTION()
	void HandleConnectError(const FString& Error);

	UFUNCTION()
	void HandleDisconnect(UDbConnection* InConnection, const FString& Error);

	UFUNCTION()
	void HandleSubscriptionApplied(FSubscriptionEventContext Context);
};
