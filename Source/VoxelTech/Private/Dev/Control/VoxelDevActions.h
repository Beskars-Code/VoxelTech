#pragma once

#include "CoreMinimal.h"
#include "Dev/Control/VoxelDevAction.h"

/**
 * Every action an agent can queue, by name. A line is the name, a space, then the action's arguments
 * ("chat /tp me 0 260 0"). A new action is a factory in Actions/ added by that file's Add*Actions.
 */
class FVoxelDevActions
{
public:
	FVoxelDevActions();

	void Add(const FString& Name, const FString& Usage, FVoxelDevActionFactory Factory);

	/** The action a line names, or null with Error set. */
	TUniquePtr<IVoxelDevAction> Build(const FString& Line, FString& Error) const;

	/** One "name usage" line per action, sorted by name. */
	FString Describe() const;

private:
	struct FEntry
	{
		FString Usage;
		FVoxelDevActionFactory Factory;
	};
	TMap<FString, FEntry> Entries;
};

// Each file in Actions/ adds its actions.
void AddFlowActions(FVoxelDevActions& Actions);
void AddChatActions(FVoxelDevActions& Actions);
void AddViewActions(FVoxelDevActions& Actions);
void AddScreenshotActions(FVoxelDevActions& Actions);
void AddMoveActions(FVoxelDevActions& Actions);
void AddHandActions(FVoxelDevActions& Actions);
void AddScreenActions(FVoxelDevActions& Actions);
void AddStateActions(FVoxelDevActions& Actions);
