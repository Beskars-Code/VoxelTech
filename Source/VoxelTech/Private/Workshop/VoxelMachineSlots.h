#pragma once

#include "CoreMinimal.h"
#include "Workshop/VoxelBlockSlots.h"

class UVoxelItemsSubsystem;
class UWorld;

/**
 * A fuel-burning machine's slots (a furnace), like Minecraft's: its input slots above a flame and its fuel slots, an
 * arrow to its output slots. The flame shows how much of the fuel burning now is left, the arrow how far the run in
 * progress is (both from the server's machine row). A click on the player's stack sends a fuel to the fuel slots and
 * anything else to the input.
 */
class FVoxelMachineSlots : public IVoxelBlockSlots
{
public:
	FVoxelMachineSlots(UWorld& InWorld, uint64 InEntity);

	virtual TSharedRef<SWidget> Build(const TSharedRef<FVoxelItemKeys>& Keys) override;
	virtual TOptional<uint64> Into(const FItemStackType& Stack) const override;

private:
	/** One role's slots in a row, which tell Keys what they are pointed at. */
	TSharedRef<SWidget> BuildGrid(const TSharedRef<FVoxelItemKeys>& Keys, const TOptional<uint64>& Container, const FText& EmptyLabel) const;
	TSharedRef<SWidget> BuildFlame() const;
	TSharedRef<SWidget> BuildArrow() const;
	/** How much of the fuel burning now is left, from 1 down to 0. */
	float FuelLeft() const;
	/** How far the run in progress is, from 0 to 1; 0 while the machine makes nothing. */
	float RunDone() const;

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UVoxelItemsSubsystem> Items;
	/** The machine's block_entity ID, and its containers, found when the screen is built. */
	uint64 Entity = 0;
	TOptional<uint64> Input;
	TOptional<uint64> Fuel;
	TOptional<uint64> Output;
};
