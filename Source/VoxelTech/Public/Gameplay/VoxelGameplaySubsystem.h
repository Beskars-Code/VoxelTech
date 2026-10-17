#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoxelGameplaySubsystem.generated.h"

class FVoxelGameplayCore;

/**
 * Builds the gameplay library (creatures, items, movement) from the definitions the
 * server sends, once the tables are ready. Creatures and item screens read it here.
 */
UCLASS()
class VOXELTECH_API UVoxelGameplaySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Null until the server's definitions have arrived (see OnReady). */
	const FVoxelGameplayCore* GetCore() const { return Core.Get(); }
	/** The same core for work on other threads (drawing item icons): it stays alive until that work lets go. Its calls only read. */
	TSharedPtr<const FVoxelGameplayCore> GetSharedCore() const { return Core; }

	/** Fires once, when the core is built. Check GetCore() first: it does not fire again for late listeners. */
	FSimpleMulticastDelegate OnReady;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Build();

	TSharedPtr<FVoxelGameplayCore> Core;
	FDelegateHandle TablesReadyHandle;
};
