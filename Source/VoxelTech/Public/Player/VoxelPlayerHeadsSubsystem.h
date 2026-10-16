#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/ItemStackType.g.h"
#include "VoxelPlayerHeadsSubsystem.generated.h"

class UTexture2D;

/**
 * Every player's head as a small picture, drawn from what they wear, for the
 * chat (and later the player list). Each different look is drawn once; a
 * player's look is read again after any item moves.
 */
UCLASS()
class VOXELTECH_API UVoxelPlayerHeadsSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** The player's head, or null before the game's definitions arrived. */
	UTexture2D* HeadOf(const FSpacetimeDBIdentity& Player);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	/** The items the player wears, in slot order: what their head looks like. */
	TArray<FString> WornBy(const FSpacetimeDBIdentity& Player) const;
	void ForgetLooks();

	UFUNCTION()
	void HandleInsert(const FEventContext& Context, const FItemStackType& NewRow);

	UFUNCTION()
	void HandleUpdate(const FEventContext& Context, const FItemStackType& OldRow, const FItemStackType& NewRow);

	UFUNCTION()
	void HandleDelete(const FEventContext& Context, const FItemStackType& OldRow);

	/** Each player's look, as the worn item IDs joined. */
	TMap<FSpacetimeDBIdentity, FString> LookOf;
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Heads;
	FDelegateHandle TablesReadyHandle;
};
