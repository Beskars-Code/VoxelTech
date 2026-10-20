#include "Items/VoxelItemsSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemIcons.h"
#include "ModuleBindings/Tables/ContainerTable.g.h"
#include "ModuleBindings/Tables/ItemStackTable.g.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelItems, Log, All);

bool UVoxelItemsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelItemsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	Icons = NewObject<UVoxelItemIcons>(this);
	Icons->Start(InWorld);
	UVoxelConnectionSubsystem* ConnectionSubsystem = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (ConnectionSubsystem->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = ConnectionSubsystem->OnTablesReady.AddUObject(this, &UVoxelItemsSubsystem::Start);
}

void UVoxelItemsSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	UVoxelConnectionSubsystem* ConnectionSubsystem = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
	if (ConnectionSubsystem)
	{
		ConnectionSubsystem->OnTablesReady.Remove(TablesReadyHandle);
		if (UDbConnection* Db = ConnectionSubsystem->GetConnection())
		{
			Db->Db->Container->OnInsert.RemoveAll(this);
			Db->Db->ItemStack->OnInsert.RemoveAll(this);
			Db->Db->ItemStack->OnUpdate.RemoveAll(this);
			Db->Db->ItemStack->OnDelete.RemoveAll(this);
			Db->Reducers->OnQuickMove.RemoveAll(this);
			Db->Reducers->OnMoveStack.RemoveAll(this);
			Db->Reducers->OnCreativeTake.RemoveAll(this);
			Db->Reducers->OnCreativePlace.RemoveAll(this);
			Db->Reducers->OnSplitStack.RemoveAll(this);
			Db->Reducers->OnDropItem.RemoveAll(this);
		}
	}
	if (Icons)
	{
		Icons->Stop();
	}
	Super::Deinitialize();
}

UDbConnection* UVoxelItemsSubsystem::Connection() const
{
	return GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
}

void UVoxelItemsSubsystem::Start()
{
	UDbConnection* Db = Connection();
	if (!Db->TryGetIdentity(Me))
	{
		UE_LOG(LogVoxelItems, Error, TEXT("Connected without an identity: items unavailable."));
		return;
	}
	Db->Db->Container->OnInsert.AddDynamic(this, &UVoxelItemsSubsystem::HandleContainerInsert);
	Db->Db->ItemStack->OnInsert.AddDynamic(this, &UVoxelItemsSubsystem::HandleStackInsert);
	Db->Db->ItemStack->OnUpdate.AddDynamic(this, &UVoxelItemsSubsystem::HandleStackUpdate);
	Db->Db->ItemStack->OnDelete.AddDynamic(this, &UVoxelItemsSubsystem::HandleStackDelete);
	Db->Reducers->OnQuickMove.AddDynamic(this, &UVoxelItemsSubsystem::HandleQuickMove);
	Db->Reducers->OnMoveStack.AddDynamic(this, &UVoxelItemsSubsystem::HandleMoveStack);
	Db->Reducers->OnCreativeTake.AddDynamic(this, &UVoxelItemsSubsystem::HandleCreativeTake);
	Db->Reducers->OnCreativePlace.AddDynamic(this, &UVoxelItemsSubsystem::HandleCreativePlace);
	Db->Reducers->OnSplitStack.AddDynamic(this, &UVoxelItemsSubsystem::HandleSplitStack);
	Db->Reducers->OnDropItem.AddDynamic(this, &UVoxelItemsSubsystem::HandleDropItem);
	for (const FContainerType& Container : Db->Db->Container->Iter())
	{
		if (Container.Owner == Me)
		{
			Containers.Add(Container.Id, Container);
		}
	}
	for (const FItemStackType& Stack : Db->Db->ItemStack->Iter())
	{
		PutStack(Stack);
	}
	UE_LOG(LogVoxelItems, Log, TEXT("Items ready: %d containers"), Containers.Num());
	for (const TPair<uint64, FContainerType>& Container : Containers)
	{
		OnContainerChanged.Broadcast(Container.Key);
	}
}

TOptional<uint64> UVoxelItemsSubsystem::FindContainer(EContainerKindType Kind) const
{
	for (const TPair<uint64, FContainerType>& Container : Containers)
	{
		if (Container.Value.Kind == Kind)
		{
			return Container.Key;
		}
	}
	return {};
}

int32 UVoxelItemsSubsystem::ContainerSize(uint64 Container) const
{
	const FContainerType* Found = Containers.Find(Container);
	return Found ? static_cast<int32>(Found->Size) : 0;
}

const FItemStackType* UVoxelItemsSubsystem::StackAt(uint64 Container, uint32 Slot) const
{
	const TMap<uint32, FItemStackType>* Slots = Stacks.Find(Container);
	return Slots ? Slots->Find(Slot) : nullptr;
}

TArray<FString> UVoxelItemsSubsystem::ItemsIn(uint64 Container) const
{
	TArray<FString> Items;
	if (const TMap<uint32, FItemStackType>* Slots = Stacks.Find(Container))
	{
		TArray<uint32> Order;
		Slots->GetKeys(Order);
		Order.Sort();
		for (const uint32 Slot : Order)
		{
			Items.Add(Slots->FindChecked(Slot).Item);
		}
	}
	return Items;
}

void UVoxelItemsSubsystem::QuickMove(uint64 Container, uint32 Slot)
{
	Connection()->Reducers->QuickMove(Container, Slot);
}

void UVoxelItemsSubsystem::MoveStack(uint64 FromContainer, uint32 FromSlot, uint64 ToContainer, uint32 ToSlot)
{
	Connection()->Reducers->MoveStack(FromContainer, FromSlot, ToContainer, ToSlot);
}

void UVoxelItemsSubsystem::CreativeTake(const FString& Item, uint32 HotbarSlot)
{
	Connection()->Reducers->CreativeTake(Item, HotbarSlot);
}

void UVoxelItemsSubsystem::CreativePlace(const FString& Item, uint64 Container, uint32 Slot)
{
	Connection()->Reducers->CreativePlace(Item, Container, Slot);
}

int32 UVoxelItemsSubsystem::StackSize(const FString& Item) const
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const TOptional<FVoxelItemInfo> Info = Core ? Core->Item(Item) : TOptional<FVoxelItemInfo>();
	return Info ? Info->Stack : 1;
}

void UVoxelItemsSubsystem::SplitStack(uint64 Container, uint32 Slot)
{
	Connection()->Reducers->SplitStack(Container, Slot);
}

void UVoxelItemsSubsystem::DropFromHotbar(uint32 Slot, bool bWholeStack, float Yaw)
{
	const TOptional<uint64> Hotbar = FindContainer(EContainerKindType::Hotbar);
	if (Hotbar && StackAt(*Hotbar, Slot))
	{
		Connection()->Reducers->DropItem(*Hotbar, Slot, bWholeStack, Yaw);
	}
}

int32 UVoxelItemsSubsystem::CountCarried(const FString& Item) const
{
	int32 Carried = 0;
	for (const EContainerKindType Kind : {EContainerKindType::Backpack, EContainerKindType::Hotbar})
	{
		const TOptional<uint64> Container = FindContainer(Kind);
		Carried += Container ? CountIn(*Container, Item) : 0;
	}
	return Carried;
}

int32 UVoxelItemsSubsystem::CountIn(uint64 Container, const FString& Item) const
{
	int32 Count = 0;
	for (int32 Slot = 0; Slot < ContainerSize(Container); ++Slot)
	{
		const FItemStackType* Stack = StackAt(Container, static_cast<uint32>(Slot));
		Count += Stack && Stack->Item == Item ? static_cast<int32>(Stack->Count) : 0;
	}
	return Count;
}

void UVoxelItemsSubsystem::HandleCreativeTake(const FReducerEventContext& Context, const FString& Item, uint32 HotbarSlot)
{
	NoteResult(Context);
}

void UVoxelItemsSubsystem::HandleCreativePlace(const FReducerEventContext& Context, const FString& Item, uint64 Container, uint32 Slot)
{
	NoteResult(Context);
}

FText UVoxelItemsSubsystem::ItemName(const FString& Item) const
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const TOptional<FVoxelItemInfo> Info = Core ? Core->Item(Item) : TOptional<FVoxelItemInfo>();
	return FText::FromString(Info ? Info->Name : Item);
}

UTexture2D* UVoxelItemsSubsystem::ItemIcon(const FString& Item)
{
	return Icons ? Icons->Find(Item) : nullptr;
}

void UVoxelItemsSubsystem::PutStack(const FItemStackType& Stack)
{
	if (IsMine(Stack.Container))
	{
		Stacks.FindOrAdd(Stack.Container).Add(Stack.Slot, Stack);
	}
}

void UVoxelItemsSubsystem::TakeStack(const FItemStackType& Stack)
{
	TMap<uint32, FItemStackType>* Slots = Stacks.Find(Stack.Container);
	const FItemStackType* There = Slots ? Slots->Find(Stack.Slot) : nullptr;
	if (There && There->Id == Stack.Id)
	{
		Slots->Remove(Stack.Slot);
	}
}

void UVoxelItemsSubsystem::HandleContainerInsert(const FEventContext& Context, const FContainerType& NewRow)
{
	if (NewRow.Owner != Me)
	{
		return;
	}
	Containers.Add(NewRow.Id, NewRow);
	for (const FItemStackType& Stack : Connection()->Db->ItemStack->Iter())
	{
		if (Stack.Container == NewRow.Id)
		{
			PutStack(Stack);
		}
	}
	OnContainerChanged.Broadcast(NewRow.Id);
}

void UVoxelItemsSubsystem::HandleStackInsert(const FEventContext& Context, const FItemStackType& NewRow)
{
	PutStack(NewRow);
	if (IsMine(NewRow.Container))
	{
		OnContainerChanged.Broadcast(NewRow.Container);
	}
}

void UVoxelItemsSubsystem::HandleStackUpdate(const FEventContext& Context, const FItemStackType& OldRow, const FItemStackType& NewRow)
{
	// A swap updates two rows in one transaction; the second may land where the first one was.
	TakeStack(OldRow);
	PutStack(NewRow);
	if (IsMine(OldRow.Container))
	{
		OnContainerChanged.Broadcast(OldRow.Container);
	}
	if (NewRow.Container != OldRow.Container && IsMine(NewRow.Container))
	{
		OnContainerChanged.Broadcast(NewRow.Container);
	}
}

void UVoxelItemsSubsystem::HandleStackDelete(const FEventContext& Context, const FItemStackType& DeletedRow)
{
	TakeStack(DeletedRow);
	if (IsMine(DeletedRow.Container))
	{
		OnContainerChanged.Broadcast(DeletedRow.Container);
	}
}

void UVoxelItemsSubsystem::HandleQuickMove(const FReducerEventContext& Context, uint64 Container, uint32 Slot)
{
	NoteResult(Context);
}

void UVoxelItemsSubsystem::HandleMoveStack(
	const FReducerEventContext& Context, uint64 FromContainer, uint32 FromSlot, uint64 ToContainer, uint32 ToSlot)
{
	NoteResult(Context);
}

void UVoxelItemsSubsystem::HandleSplitStack(const FReducerEventContext& Context, uint64 Container, uint32 Slot)
{
	NoteResult(Context);
}

void UVoxelItemsSubsystem::HandleDropItem(const FReducerEventContext& Context, uint64 Container, uint32 Slot, bool WholeStack, float Yaw)
{
	NoteResult(Context);
}

void UVoxelItemsSubsystem::NoteResult(const FReducerEventContext& Context)
{
	if (Context.Event.CallerIdentity != Me)
	{
		return;
	}
	if (Context.Event.Status.IsFailed())
	{
		LastRefusal = FText::FromString(Context.Event.Status.GetAsFailed());
		UE_LOG(LogVoxelItems, Log, TEXT("The server refused a move: %s"), *LastRefusal.ToString());
		return;
	}
	LastRefusal = FText::GetEmpty();
}
