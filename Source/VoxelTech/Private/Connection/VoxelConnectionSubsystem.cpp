#include "Connection/VoxelConnectionSubsystem.h"

#include "Connection/Credentials.h"
#include "Containers/Ticker.h"
#include "ModuleBindings/Tables/PlayerTable.g.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelConnection, Log, All);

namespace
{
	FString ToFString(const std::string& Sql)
	{
		return FString(UTF8_TO_TCHAR(Sql.c_str()));
	}

	/**
	 * Every table except generated-column receipts and unedited sections.
	 * Near and far terrain share the generator; player edits remain authoritative everywhere.
	 */
	TArray<FString> BaseQueries()
	{
		TArray<FString> Queries = FQueryBuilder::AllTablesSqlQueries();
		Queries.Remove(ToFString(FQueryBuilder().From.Section().into_sql()));
		Queries.Remove(ToFString(FQueryBuilder().From.GeneratedColumn().into_sql()));
		Queries.Add(ToFString(FQueryBuilder().From.Section().Where([](const FSectionCols& Section) { return Section.Edited.Eq(true); }).into_sql()));
		return Queries;
	}
}

void UVoxelConnectionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FOnConnectDelegate ConnectDelegate;
	BIND_DELEGATE_SAFE(ConnectDelegate, this, UVoxelConnectionSubsystem, HandleConnect);
	FOnConnectErrorDelegate ConnectErrorDelegate;
	BIND_DELEGATE_SAFE(ConnectErrorDelegate, this, UVoxelConnectionSubsystem, HandleConnectError);
	FOnDisconnectDelegate DisconnectDelegate;
	BIND_DELEGATE_SAFE(DisconnectDelegate, this, UVoxelConnectionSubsystem, HandleDisconnect);

	// The saved token (GameUserSettings.ini) keeps the same player identity across launches.
	UCredentials::Init(TEXT("VoxelTechToken"));
	const FString Token = UCredentials::LoadToken();

	UDbConnectionBuilder* Builder = UDbConnection::Builder()
		->WithUri(ServerUri)
		->WithDatabaseName(DatabaseName)
		->OnConnect(ConnectDelegate)
		->OnConnectError(ConnectErrorDelegate)
		->OnDisconnect(DisconnectDelegate);
	if (!Token.IsEmpty())
	{
		Builder->WithToken(Token);
	}

	UE_LOG(LogVoxelConnection, Log, TEXT("Connecting to %s, database '%s'"), *ServerUri, *DatabaseName);
	Connection = Builder->Build();
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UVoxelConnectionSubsystem::TickConnection));
}

bool UVoxelConnectionSubsystem::TickConnection(float DeltaTime)
{
	if (!Connection) { return false; }
	const double Began = FPlatformTime::Seconds();
	Connection->FrameTick();
	const double Elapsed = FPlatformTime::Seconds() - Began;
	if (Elapsed >= 0.05)
	{
		UE_LOG(LogVoxelConnection, Warning, TEXT("Connection FrameTick took %.3f seconds"), Elapsed);
	}
	return true;
}

void UVoxelConnectionSubsystem::Deinitialize()
{
	if (Connection)
	{
		Connection->Disconnect();
		Connection = nullptr;
	}
	Super::Deinitialize();
}

void UVoxelConnectionSubsystem::HandleConnect(UDbConnection* InConnection, FSpacetimeDBIdentity Identity, const FString& Token)
{
	UE_LOG(LogVoxelConnection, Log, TEXT("Connected as %s"), *Identity.ToHex());
	Problem = FText::GetEmpty();
	UCredentials::SaveToken(Token);

	FOnSubscriptionApplied AppliedDelegate;
	BIND_DELEGATE_SAFE(AppliedDelegate, this, UVoxelConnectionSubsystem, HandleSubscriptionApplied);
	FOnSubscriptionError ErrorDelegate;
	BIND_DELEGATE_SAFE(ErrorDelegate, this, UVoxelConnectionSubsystem, HandleSubscriptionError);
	InConnection->SubscriptionBuilder()->OnApplied(AppliedDelegate)->OnError(ErrorDelegate)->Subscribe(BaseQueries());
}

void UVoxelConnectionSubsystem::HandleConnectError(const FString& Error)
{
	UE_LOG(LogVoxelConnection, Error, TEXT("Connection failed: %s. Is 'spacetime start' running?"), *Error);
	Problem = NSLOCTEXT("VoxelConnection", "ConnectFailed", "Cannot reach the server. Is 'spacetime start' running?");
}

void UVoxelConnectionSubsystem::HandleDisconnect(UDbConnection* InConnection, const FString& Error)
{
	bTablesReady = false;
	UE_LOG(LogVoxelConnection, Warning, TEXT("Disconnected: %s"), Error.IsEmpty() ? TEXT("closed") : *Error);
	Problem = NSLOCTEXT("VoxelConnection", "Disconnected", "Lost the connection to the server.");
}

void UVoxelConnectionSubsystem::HandleSubscriptionApplied(FSubscriptionEventContext Context)
{
	const TArray<FPlayerType> Players = Connection->Db->Player->Iter();
	const int32 OnlineCount = Players.FilterByPredicate([](const FPlayerType& Player) { return Player.Online; }).Num();
	UE_LOG(LogVoxelConnection, Log, TEXT("Subscribed: %d players known, %d online"), Players.Num(), OnlineCount);
	if (!bTablesReady)
	{
		bTablesReady = true;
		OnTablesReady.Broadcast();
	}
}

void UVoxelConnectionSubsystem::HandleSubscriptionError(FErrorContext Context)
{
	UE_LOG(LogVoxelConnection, Error, TEXT("The server refused the tables: %s. Is the published module the same version as the bindings?"), *Context.Error);
	Problem = NSLOCTEXT("VoxelConnection", "SubscribeFailed", "The server refused the game's tables. Is the published server the same version as the game?");
}
