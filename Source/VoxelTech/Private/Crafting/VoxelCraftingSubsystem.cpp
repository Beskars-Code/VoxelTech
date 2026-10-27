#include "Crafting/VoxelCraftingSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemsSubsystem.h"
#include "ModuleBindings/Tables/MyCraftJobTable.g.h"

namespace
{
	UDbConnection* ConnectionOf(const UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		return Connection ? Connection->GetConnection() : nullptr;
	}
}

bool UVoxelCraftingSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelCraftingSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	ContainerChangedHandle = InWorld.GetSubsystem<UVoxelItemsSubsystem>()->OnContainerChanged.AddUObject(this, &UVoxelCraftingSubsystem::HandleContainerChanged);
	UVoxelGameplaySubsystem* Gameplay = InWorld.GetSubsystem<UVoxelGameplaySubsystem>();
	if (Gameplay->GetCore())
	{
		LoadRecipes();
	}
	else
	{
		GameplayReadyHandle = Gameplay->OnReady.AddUObject(this, &UVoxelCraftingSubsystem::LoadRecipes);
	}
	UVoxelConnectionSubsystem* Connection = InWorld.GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	if (Connection->AreTablesReady())
	{
		Start();
		return;
	}
	TablesReadyHandle = Connection->OnTablesReady.AddUObject(this, &UVoxelCraftingSubsystem::Start);
}

void UVoxelCraftingSubsystem::Deinitialize()
{
	const UGameInstance* GameInstance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (UVoxelConnectionSubsystem* Connection = GameInstance ? GameInstance->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr)
	{
		Connection->OnTablesReady.Remove(TablesReadyHandle);
	}
	if (UVoxelGameplaySubsystem* Gameplay = GetWorld() ? GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>() : nullptr)
	{
		Gameplay->OnReady.Remove(GameplayReadyHandle);
	}
	if (UVoxelItemsSubsystem* Items = GetWorld() ? GetWorld()->GetSubsystem<UVoxelItemsSubsystem>() : nullptr)
	{
		Items->OnContainerChanged.Remove(ContainerChangedHandle);
	}
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Db->MyCraftJob->OnInsert.RemoveAll(this);
		Db->Db->MyCraftJob->OnUpdate.RemoveAll(this);
		Db->Db->MyCraftJob->OnDelete.RemoveAll(this);
		Db->Reducers->OnCraftGrid.RemoveAll(this);
		Db->Reducers->OnFillGrid.RemoveAll(this);
		Db->Reducers->OnEmptyGrid.RemoveAll(this);
		Db->Reducers->OnCancelCraft.RemoveAll(this);
	}
	Super::Deinitialize();
}

void UVoxelCraftingSubsystem::Start()
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	if (!Db)
	{
		return;
	}
	Db->Db->MyCraftJob->OnInsert.AddDynamic(this, &UVoxelCraftingSubsystem::HandleJobInsert);
	Db->Db->MyCraftJob->OnUpdate.AddDynamic(this, &UVoxelCraftingSubsystem::HandleJobUpdate);
	Db->Db->MyCraftJob->OnDelete.AddDynamic(this, &UVoxelCraftingSubsystem::HandleJobDelete);
	Db->Reducers->OnCraftGrid.AddDynamic(this, &UVoxelCraftingSubsystem::HandleCraftGrid);
	Db->Reducers->OnFillGrid.AddDynamic(this, &UVoxelCraftingSubsystem::HandleFillGrid);
	Db->Reducers->OnEmptyGrid.AddDynamic(this, &UVoxelCraftingSubsystem::HandleEmptyGrid);
	Db->Reducers->OnCancelCraft.AddDynamic(this, &UVoxelCraftingSubsystem::HandleCancelCraft);
	ReadQueue();
}

void UVoxelCraftingSubsystem::ReadQueue()
{
	UDbConnection* Db = ConnectionOf(GetWorld());
	Queue = Db ? Db->Db->MyCraftJob->Iter() : TArray<FCraftJobType>();
	Queue.Sort([](const FCraftJobType& A, const FCraftJobType& B) { return A.Position < B.Position; });
	OnQueueChanged.Broadcast();
}

int32 UVoxelCraftingSubsystem::ItemsLeft(const FCraftJobType& Job) const
{
	const FVoxelRecipe* Recipe = FindRecipe(Job.Recipe);
	return Recipe ? static_cast<int32>(Job.Remaining) * Recipe->Result.Count : 0;
}

TOptional<float> UVoxelCraftingSubsystem::GetSecondsLeft() const
{
	if (Queue.IsEmpty() || !Queue[0].DoneAt.bHasValue)
	{
		return {};
	}
	return FMath::Max(0.f, static_cast<float>((Queue[0].DoneAt.Value.ToFDateTime() - FDateTime::UtcNow()).GetTotalSeconds()));
}

TOptional<float> UVoxelCraftingSubsystem::GetProgress() const
{
	const FVoxelRecipe* Recipe = Queue.IsEmpty() ? nullptr : FindRecipe(Queue[0].Recipe);
	const TOptional<float> Left = GetSecondsLeft();
	if (!Recipe || !Left || Recipe->Seconds <= 0.f)
	{
		return {};
	}
	return FMath::Clamp(1.f - *Left / Recipe->Seconds, 0.f, 1.f);
}

void UVoxelCraftingSubsystem::LoadRecipes()
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	Recipes = Core->Recipes();
	MachineRecipes = Core->MachineRecipes();
	UpdateGridMatch();
}

const FVoxelRecipe* UVoxelCraftingSubsystem::FindRecipe(const FString& Id) const
{
	return Recipes.FindByPredicate([&Id](const FVoxelRecipe& Recipe) { return Recipe.Id == Id; });
}

bool UVoxelCraftingSubsystem::CraftsHere(const FVoxelRecipe& Recipe) const
{
	return Recipe.Station == EVoxelStation::Hand || Bench.IsSet();
}

int32 UVoxelCraftingSubsystem::CountForGrid(const TArray<FString>& Choices) const
{
	const UVoxelItemsSubsystem* Items = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>();
	const TOptional<uint64> Grid = Items->FindContainer(EContainerKindType::CraftingGrid);
	int32 Count = 0;
	for (const FString& Item : Choices)
	{
		Count += Items->CountCarried(Item) + (Grid ? Items->CountIn(*Grid, Item) : 0);
	}
	return Count;
}

void UVoxelCraftingSubsystem::HandleContainerChanged(uint64 Container)
{
	if (GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->FindContainer(EContainerKindType::CraftingGrid) == Container)
	{
		UpdateGridMatch();
	}
}

void UVoxelCraftingSubsystem::UpdateGridMatch()
{
	const UVoxelItemsSubsystem* Items = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>();
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const TOptional<uint64> Grid = Items->FindContainer(EContainerKindType::CraftingGrid);
	GridMatch = FVoxelGridMatch();
	if (!Core || !Grid)
	{
		return;
	}
	TArray<FVoxelItemCount> Cells;
	for (int32 Slot = 0; Slot < FVoxelGameplayCore::GridCells; ++Slot)
	{
		const FItemStackType* Stack = Items->StackAt(*Grid, static_cast<uint32>(Slot));
		Cells.Add(Stack ? FVoxelItemCount{Stack->Item, static_cast<int32>(Stack->Count)} : FVoxelItemCount());
	}
	GridMatch = Core->MatchGrid(Cells);
}

void UVoxelCraftingSubsystem::CraftGrid(bool bAll)
{
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		// The server crafts workbench recipes only for a bench in reach; 0 means the player's own grid.
		Db->Reducers->CraftGrid(bAll, Bench.Get(0));
	}
}

void UVoxelCraftingSubsystem::FillGrid(const FString& Recipe, bool bAll)
{
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Reducers->FillGrid(Recipe, bAll, Bench.Get(0));
	}
}

void UVoxelCraftingSubsystem::EmptyGrid()
{
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Reducers->EmptyGrid();
	}
}

void UVoxelCraftingSubsystem::Cancel(uint64 Job)
{
	if (UDbConnection* Db = ConnectionOf(GetWorld()))
	{
		Db->Reducers->CancelCraft(Job);
	}
}

void UVoxelCraftingSubsystem::HandleJobInsert(const FEventContext& Context, const FCraftJobType& NewRow)
{
	ReadQueue();
}

void UVoxelCraftingSubsystem::HandleJobUpdate(const FEventContext& Context, const FCraftJobType& OldRow, const FCraftJobType& NewRow)
{
	ReadQueue();
}

void UVoxelCraftingSubsystem::HandleJobDelete(const FEventContext& Context, const FCraftJobType& DeletedRow)
{
	ReadQueue();
}

void UVoxelCraftingSubsystem::HandleCraftGrid(const FReducerEventContext& Context, bool bAll, uint64 InBench)
{
	GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->NoteResult(Context);
}

void UVoxelCraftingSubsystem::HandleFillGrid(const FReducerEventContext& Context, const FString& Recipe, bool bAll, uint64 InBench)
{
	GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->NoteResult(Context);
}

void UVoxelCraftingSubsystem::HandleEmptyGrid(const FReducerEventContext& Context)
{
	GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->NoteResult(Context);
}

void UVoxelCraftingSubsystem::HandleCancelCraft(const FReducerEventContext& Context, uint64 Job)
{
	GetWorld()->GetSubsystem<UVoxelItemsSubsystem>()->NoteResult(Context);
}
