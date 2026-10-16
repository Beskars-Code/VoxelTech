#include "Bookmarks/VoxelBookmarksSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Items/VoxelItemsSubsystem.h"
#include "ModuleBindings/Tables/MyBookmarkTable.g.h"

namespace
{
	UDbConnection* ConnectionOf(const UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Connection ? Connection->GetConnection() : nullptr;
	}
}

bool UVoxelBookmarksSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelBookmarksSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelBookmarksSubsystem::Start);
}

void UVoxelBookmarksSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
	}
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Db->MyBookmark->OnInsert.RemoveAll(this);
		Db->Db->MyBookmark->OnUpdate.RemoveAll(this);
		Db->Db->MyBookmark->OnDelete.RemoveAll(this);
		Db->Reducers->OnAddBookmark.RemoveAll(this);
		Db->Reducers->OnRemoveBookmark.RemoveAll(this);
	}
	Super::Deinitialize();
}

void UVoxelBookmarksSubsystem::Start()
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	if (!Db)
	{
		return;
	}
	Db->Db->MyBookmark->OnInsert.AddDynamic(this, &UVoxelBookmarksSubsystem::HandleRowInsert);
	Db->Db->MyBookmark->OnUpdate.AddDynamic(this, &UVoxelBookmarksSubsystem::HandleRowUpdate);
	Db->Db->MyBookmark->OnDelete.AddDynamic(this, &UVoxelBookmarksSubsystem::HandleRowDelete);
	Db->Reducers->OnAddBookmark.AddDynamic(this, &UVoxelBookmarksSubsystem::HandleAdd);
	Db->Reducers->OnRemoveBookmark.AddDynamic(this, &UVoxelBookmarksSubsystem::HandleRemove);
	ReadBookmarks();
}

void UVoxelBookmarksSubsystem::ReadBookmarks()
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	Bookmarks = Db ? Db->Db->MyBookmark->Iter() : TArray<FBookmarkType>();
	Bookmarks.Sort([](const FBookmarkType& A, const FBookmarkType& B) { return A.Position < B.Position; });
	OnChanged.Broadcast();
}

bool UVoxelBookmarksSubsystem::Has(EBookmarkKindType Kind, const FString& Target) const
{
	return GetBookmarks().ContainsByPredicate([Kind, &Target](const FBookmarkType& Bookmark) { return Bookmark.Kind == Kind && Bookmark.Target == Target; });
}

void UVoxelBookmarksSubsystem::Toggle(EBookmarkKindType Kind, const FString& Target)
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	if (!Db || Target.IsEmpty())
	{
		return;
	}
	if (Has(Kind, Target))
	{
		Db->Reducers->RemoveBookmark(Kind, Target);
	}
	else
	{
		Db->Reducers->AddBookmark(Kind, Target);
	}
}

void UVoxelBookmarksSubsystem::HandleRowInsert(const FEventContext& Context, const FBookmarkType& NewRow)
{
	ReadBookmarks();
}

void UVoxelBookmarksSubsystem::HandleRowUpdate(const FEventContext& Context, const FBookmarkType& OldRow, const FBookmarkType& NewRow)
{
	ReadBookmarks();
}

void UVoxelBookmarksSubsystem::HandleRowDelete(const FEventContext& Context, const FBookmarkType& DeletedRow)
{
	ReadBookmarks();
}

void UVoxelBookmarksSubsystem::HandleAdd(const FReducerEventContext& Context, const EBookmarkKindType& Kind, const FString& Target)
{
	GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->NoteResult(Context);
}

void UVoxelBookmarksSubsystem::HandleRemove(const FReducerEventContext& Context, const EBookmarkKindType& Kind, const FString& Target)
{
	GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->NoteResult(Context);
}
