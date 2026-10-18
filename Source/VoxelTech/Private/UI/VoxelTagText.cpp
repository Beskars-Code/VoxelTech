#include "UI/VoxelTagText.h"

FString VoxelTagText::Ids(const TArray<FVoxelTag>& Tags)
{
	TArray<FString> Written;
	for (const FVoxelTag& Tag : Tags)
	{
		Written.Add(TEXT("#") + Tag.Id);
	}
	return FString::Join(Written, TEXT(", "));
}

FString VoxelTagText::Names(const TArray<FVoxelTag>& Tags)
{
	TArray<FString> Written;
	for (const FVoxelTag& Tag : Tags)
	{
		if (!Tag.Name.IsEmpty())
		{
			Written.Add(Tag.Name);
		}
	}
	return FString::Join(Written, TEXT(", "));
}
