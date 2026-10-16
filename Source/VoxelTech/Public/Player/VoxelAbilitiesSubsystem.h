#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/PlayerAbilitiesType.g.h"
#include "VoxelAbilitiesSubsystem.generated.h"

/**
 * The local player's game mode and abilities as the server holds them
 * (`/gamemode`, `/fly`, `/god`, `/invisible`). The game only flies, breaks
 * instantly or opens the creative inventory when the server says so.
 */
UCLASS()
class VOXELTECH_API UVoxelAbilitiesSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	bool IsCreative() const { return Abilities.GameMode == EGameModeType::Creative; }
	bool CanFly() const { return Abilities.CanFly; }

	/** Fires after the server changed the local player's game mode or abilities. */
	FSimpleMulticastDelegate OnChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	void Take(const FPlayerAbilitiesType& Row);

	UFUNCTION()
	void HandleInsert(const FEventContext& Context, const FPlayerAbilitiesType& NewRow);

	UFUNCTION()
	void HandleUpdate(const FEventContext& Context, const FPlayerAbilitiesType& OldRow, const FPlayerAbilitiesType& NewRow);

	FSpacetimeDBIdentity Me;
	FPlayerAbilitiesType Abilities;
	FDelegateHandle TablesReadyHandle;
};
