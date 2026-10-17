#include "Dev/Control/VoxelDevActions.h"

FVoxelDevActions::FVoxelDevActions()
{
	AddFlowActions(*this);
	AddChatActions(*this);
	AddViewActions(*this);
	AddScreenshotActions(*this);
	AddMoveActions(*this);
	AddHandActions(*this);
	AddScreenActions(*this);
	AddStateActions(*this);
}

void FVoxelDevActions::Add(const FString& Name, const FString& Usage, FVoxelDevActionFactory Factory)
{
	check(!Entries.Contains(Name));
	Entries.Add(Name, {Usage, MoveTemp(Factory)});
}

TUniquePtr<IVoxelDevAction> FVoxelDevActions::Build(const FString& Line, FString& Error) const
{
	FString Name, Arguments;
	if (!Line.Split(TEXT(" "), &Name, &Arguments)) { Name = Line; }
	const FEntry* Entry = Entries.Find(Name);
	if (!Entry)
	{
		Error = FString::Printf(TEXT("no action '%s' (GET /actions lists them)"), *Name);
		return nullptr;
	}
	TUniquePtr<IVoxelDevAction> Action = Entry->Factory(Arguments.TrimStartAndEnd(), Error);
	if (!Action && Error.IsEmpty()) { Error = TEXT("wrong arguments"); }
	if (!Action) { Error = FString::Printf(TEXT("%s: %s. Usage: %s %s"), *Name, *Error, *Name, *Entry->Usage); }
	return Action;
}

FString FVoxelDevActions::Describe() const
{
	TArray<FString> Names;
	Entries.GetKeys(Names);
	Names.Sort();
	FString Text;
	for (const FString& Name : Names)
	{
		Text += FString::Printf(TEXT("%s %s\n"), *Name, *Entries[Name].Usage);
	}
	return Text;
}
