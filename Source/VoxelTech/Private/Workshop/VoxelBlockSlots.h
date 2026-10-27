#pragma once

#include "CoreMinimal.h"

class FVoxelItemKeys;
class SWidget;
struct FItemStackType;

/**
 * What a placed block's screen (FVoxelBlockScreen) shows above the player's backpack and belt, and where a click on
 * one of the player's stacks sends it: one implementation per kind of block that opens slots (a chest's storage, a
 * fuel machine's input, fuel and output). A new kind (a steam machine) is a new implementation and one case in
 * VoxelBlockScreens::Open.
 */
class IVoxelBlockSlots
{
public:
	virtual ~IVoxelBlockSlots() = default;
	/** The block's own slots. A click on one sends its stack back to the player (the server's quick move); pointing at one
	 *  tells Keys, so R, U, A and 1 to 9 work on its stack. */
	virtual TSharedRef<SWidget> Build(const TSharedRef<FVoxelItemKeys>& Keys) = 0;
	/** The block's container a click on one of the player's stacks sends it into; unset to leave it. */
	virtual TOptional<uint64> Into(const FItemStackType& Stack) const = 0;
};
