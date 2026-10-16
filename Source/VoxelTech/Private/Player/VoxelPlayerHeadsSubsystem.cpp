#include "Player/VoxelPlayerHeadsSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "ModuleBindings/Tables/ContainerTable.g.h"
#include "ModuleBindings/Tables/ItemStackTable.g.h"

namespace
{
	/** Pixels per side: twice the head's voxels across is plenty at chat size. */
	constexpr int32 HeadPixels = 32;

	UDbConnection* ConnectionOf(const UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Connection ? Connection->GetConnection() : nullptr;
	}
}

bool UVoxelPlayerHeadsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelPlayerHeadsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelPlayerHeadsSubsystem::Start);
}

void UVoxelPlayerHeadsSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
	}
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Db->ItemStack->OnInsert.RemoveAll(this);
		Db->Db->ItemStack->OnUpdate.RemoveAll(this);
		Db->Db->ItemStack->OnDelete.RemoveAll(this);
	}
	Super::Deinitialize();
}

void UVoxelPlayerHeadsSubsystem::Start()
{
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Db->ItemStack->OnInsert.AddDynamic(this, &UVoxelPlayerHeadsSubsystem::HandleInsert);
		Db->Db->ItemStack->OnUpdate.AddDynamic(this, &UVoxelPlayerHeadsSubsystem::HandleUpdate);
		Db->Db->ItemStack->OnDelete.AddDynamic(this, &UVoxelPlayerHeadsSubsystem::HandleDelete);
	}
}

UTexture2D* UVoxelPlayerHeadsSubsystem::HeadOf(const FSpacetimeDBIdentity& Player)
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!Core)
	{
		return nullptr;
	}
	if (!LookOf.Contains(Player))
	{
		LookOf.Add(Player, FString::Join(WornBy(Player), TEXT(",")));
	}
	const FString& Look = LookOf[Player];
	if (const TObjectPtr<UTexture2D>* Head = Heads.Find(Look))
	{
		return *Head;
	}
	UTexture2D* Head = Core->CreatePartIcon(Core->PlayerEntity(), TEXT("head"), WornBy(Player), HeadPixels);
	Heads.Add(Look, Head);
	return Head;
}

TArray<FString> UVoxelPlayerHeadsSubsystem::WornBy(const FSpacetimeDBIdentity& Player) const
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	if (!Db)
	{
		return {};
	}
	const TArray<FContainerType> Containers = Db->Db->Container->Iter();
	const FContainerType* Equipment = Containers.FindByPredicate([&Player](const FContainerType& Container)
	{
		return Container.Owner == Player && Container.Kind == EContainerKindType::Equipment;
	});
	TArray<FItemStackType> Worn;
	if (Equipment)
	{
		Worn = Db->Db->ItemStack->Iter().FilterByPredicate([Id = Equipment->Id](const FItemStackType& Stack) { return Stack.Container == Id; });
	}
	Worn.Sort([](const FItemStackType& A, const FItemStackType& B) { return A.Slot < B.Slot; });
	TArray<FString> Items;
	for (const FItemStackType& Stack : Worn)
	{
		Items.Add(Stack.Item);
	}
	return Items;
}

void UVoxelPlayerHeadsSubsystem::ForgetLooks()
{
	LookOf.Reset();
}

void UVoxelPlayerHeadsSubsystem::HandleInsert(const FEventContext& Context, const FItemStackType& NewRow)
{
	ForgetLooks();
}

void UVoxelPlayerHeadsSubsystem::HandleUpdate(const FEventContext& Context, const FItemStackType& OldRow, const FItemStackType& NewRow)
{
	ForgetLooks();
}

void UVoxelPlayerHeadsSubsystem::HandleDelete(const FEventContext& Context, const FItemStackType& OldRow)
{
	ForgetLooks();
}
