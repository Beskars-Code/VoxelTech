#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/ChatMessageType.g.h"
#include "ModuleBindings/Types/ChatReplyType.g.h"
#include "VoxelChatSubsystem.generated.h"

/** One line of chat as the game shows it. */
struct FVoxelChatLine
{
	/** Who said it, shown with their head and name; unset for a command's answer or a refusal. */
	TOptional<FSpacetimeDBIdentity> Sender;
	FText Name;
	FText Text;
	/** A command's refusal, shown in the refusal color. */
	bool bRefused = false;
	/** World time it arrived; lines that were there before the game started have none and never show in the feed. */
	TOptional<double> ArrivedAt;
};

/** The server's answer to one line this game sent: the replies the command gave, and whether it refused. */
struct FVoxelChatAnswer
{
	FString Text;
	bool bRefused = false;
};

/**
 * Chat as the server holds it: messages to everyone and the replies only the
 * local player sees (a command's answer). Sending a line is a request; the
 * server runs commands and decides what everyone sees.
 */
UCLASS()
class VOXELTECH_API UVoxelChatSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Oldest first, the most recent lines only. */
	const TArray<FVoxelChatLine>& GetLines() const { return Lines; }

	/** Sends a line: a message, or a command when it starts with '/'. Returns its ticket for FindAnswer (0: not connected and subscribed yet, nothing sent). */
	uint32 Send(const FString& Text);

	/** The answer to the line a ticket names, once the server has run it; only the last few are kept. */
	const FVoxelChatAnswer* FindAnswer(uint32 Ticket) const { return Answers.Find(Ticket); }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	/** Adds Text, one line per line break, each a copy of Template. */
	void Add(const FVoxelChatLine& Template, const FString& Text, bool bNew);
	void AddMessage(const FChatMessageType& Message, bool bNew);

	UFUNCTION()
	void HandleMessage(const FEventContext& Context, const FChatMessageType& NewRow);

	UFUNCTION()
	void HandleReply(const FEventContext& Context, const FChatReplyType& NewRow);

	UFUNCTION()
	void HandleSendChat(const FReducerEventContext& Context, const FString& Text);

	FSpacetimeDBIdentity Me;
	TArray<FVoxelChatLine> Lines;
	/** Lines sent, and lines the server has answered: it runs them in order, so answer N is line N's. */
	uint32 Sent = 0;
	uint32 Answered = 0;
	/** Replies that came with the transaction being answered (its rows arrive before its reducer event). */
	FVoxelChatAnswer Pending;
	TMap<uint32, FVoxelChatAnswer> Answers;
	FDelegateHandle TablesReadyHandle;
	/** Listening to the server's tables and answers: lines can be sent. */
	bool bStarted = false;
};
