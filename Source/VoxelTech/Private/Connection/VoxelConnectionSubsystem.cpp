#include "Connection/VoxelConnectionSubsystem.h"

#include "Connection/Credentials.h"
#include "ModuleBindings/Tables/PlayerTable.g.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelConnection, Log, All);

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
	Connection->SetAutoTicking(true);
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
	UCredentials::SaveToken(Token);

	FOnSubscriptionApplied AppliedDelegate;
	BIND_DELEGATE_SAFE(AppliedDelegate, this, UVoxelConnectionSubsystem, HandleSubscriptionApplied);
	InConnection->SubscriptionBuilder()->OnApplied(AppliedDelegate)->SubscribeToAllTables();
}

void UVoxelConnectionSubsystem::HandleConnectError(const FString& Error)
{
	UE_LOG(LogVoxelConnection, Error, TEXT("Connection failed: %s. Is 'spacetime start' running?"), *Error);
}

void UVoxelConnectionSubsystem::HandleDisconnect(UDbConnection* InConnection, const FString& Error)
{
	UE_LOG(LogVoxelConnection, Warning, TEXT("Disconnected: %s"), Error.IsEmpty() ? TEXT("closed") : *Error);
}

void UVoxelConnectionSubsystem::HandleSubscriptionApplied(FSubscriptionEventContext Context)
{
	const TArray<FPlayerType> Players = Connection->Db->Player->Iter();
	const int32 OnlineCount = Players.FilterByPredicate([](const FPlayerType& Player) { return Player.Online; }).Num();
	UE_LOG(LogVoxelConnection, Log, TEXT("Subscribed: %d players known, %d online"), Players.Num(), OnlineCount);
}
