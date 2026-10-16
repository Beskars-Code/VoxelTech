#include "Chat/VoxelChatSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ModuleBindings/Tables/ChatMessageTable.g.h"
#include "ModuleBindings/Tables/MyChatReplyTable.g.h"

namespace
{
	/** Lines kept on the client; the server keeps its own history. */
	constexpr int32 MostLines = 100;

	UDbConnection* ConnectionOf(const UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Connection ? Connection->GetConnection() : nullptr;
	}
}

bool UVoxelChatSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelChatSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelChatSubsystem::Start);
}

void UVoxelChatSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
	}
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Db->ChatMessage->OnInsert.RemoveAll(this);
		Db->Db->MyChatReply->OnInsert.RemoveAll(this);
		Db->Reducers->OnSendChat.RemoveAll(this);
	}
	Super::Deinitialize();
}

void UVoxelChatSubsystem::Start()
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	if (!Db || !Db->TryGetIdentity(Me))
	{
		return;
	}
	TArray<FChatMessageType> History = Db->Db->ChatMessage->Iter();
	History.Sort([](const FChatMessageType& A, const FChatMessageType& B) { return A.Id < B.Id; });
	for (const FChatMessageType& Message : History)
	{
		AddMessage(Message, false);
	}
	Db->Db->ChatMessage->OnInsert.AddDynamic(this, &UVoxelChatSubsystem::HandleMessage);
	Db->Db->MyChatReply->OnInsert.AddDynamic(this, &UVoxelChatSubsystem::HandleReply);
	Db->Reducers->OnSendChat.AddDynamic(this, &UVoxelChatSubsystem::HandleSendChat);
}

void UVoxelChatSubsystem::Send(const FString& Text)
{
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Reducers->SendChat(Text);
	}
}

void UVoxelChatSubsystem::AddMessage(const FChatMessageType& Message, bool bNew)
{
	FVoxelChatLine Line;
	Line.Sender = Message.Sender;
	Line.Name = FText::FromString(Message.SenderName);
	Add(Line, Message.Text, bNew);
}

void UVoxelChatSubsystem::Add(const FVoxelChatLine& Template, const FString& Text, bool bNew)
{
	TArray<FString> Parts;
	Text.ParseIntoArray(Parts, TEXT("\n"));
	for (const FString& Part : Parts)
	{
		FVoxelChatLine Line = Template;
		Line.Text = FText::FromString(Part);
		if (bNew)
		{
			Line.ArrivedAt = GetWorld()->GetTimeSeconds();
		}
		Lines.Add(Line);
	}
	if (Lines.Num() > MostLines)
	{
		Lines.RemoveAt(0, Lines.Num() - MostLines);
	}
}

void UVoxelChatSubsystem::HandleMessage(const FEventContext& Context, const FChatMessageType& NewRow)
{
	AddMessage(NewRow, true);
}

void UVoxelChatSubsystem::HandleReply(const FEventContext& Context, const FChatReplyType& NewRow)
{
	FVoxelChatLine Line;
	Line.bRefused = NewRow.Refused;
	Add(Line, NewRow.Text, true);
}

void UVoxelChatSubsystem::HandleSendChat(const FReducerEventContext& Context, const FString& Text)
{
	if (Context.Event.CallerIdentity == Me && Context.Event.Status.IsFailed())
	{
		FVoxelChatLine Line;
		Line.bRefused = true;
		Add(Line, Context.Event.Status.GetAsFailed(), true);
	}
}
