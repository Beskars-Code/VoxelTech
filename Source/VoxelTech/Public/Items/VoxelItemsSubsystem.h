#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ModuleBindings/SpacetimeDBClient.g.h"
#include "ModuleBindings/Types/BlockContainerType.g.h"
#include "ModuleBindings/Types/ContainerKindType.g.h"
#include "ModuleBindings/Types/ContainerType.g.h"
#include "ModuleBindings/Types/ItemStackType.g.h"
#include "ModuleBindings/Types/SlotRoleType.g.h"
#include "VoxelItemsSubsystem.generated.h"

class UTexture2D;
class UVoxelItemIcons;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnVoxelContainerChanged, uint64 /* Container */);

/**
 * The items the local player can reach as the server holds them: their own containers (backpack, belt, equipment,
 * crafting grid), the containers of placed blocks (a chest's slots, a furnace's input, fuel and output: the server's
 * block_container rows), and the stacks in each slot, kept in step with the server's tables. Screens and creatures
 * read it; moves are requests to the server, which decides.
 */
UCLASS()
class VOXELTECH_API UVoxelItemsSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** The player's container of a kind, once the server has created it. */
	TOptional<uint64> FindContainer(EContainerKindType Kind) const;
	/** A placed block's container with that role (a chest's Storage, a furnace's Fuel), by the block's block_entity ID. */
	TOptional<uint64> FindBlockContainer(uint64 Entity, ESlotRoleType Role) const;
	int32 ContainerSize(uint64 Container) const;
	/** How many of an item one slot of a container holds: the server's rule for the container's full stack (vt_slot_limit).
	 *  0 for an unknown item or container. */
	int32 SlotLimit(const FString& Item, uint64 Container) const;
	/** The stack in a slot, or null when the slot is empty. */
	const FItemStackType* StackAt(uint64 Container, uint32 Slot) const;
	/** Every item ID in a container, in slot order. */
	TArray<FString> ItemsIn(uint64 Container) const;

	/** Asks the server to send a slot's stack where it belongs (worn to backpack, wearable to its slot, a block's slot to the backpack). */
	void QuickMove(uint64 Container, uint32 Slot);
	/** Asks the server to send a slot's stack into another container the player has open, such as a chest's or a furnace's fuel. */
	void QuickMoveInto(uint64 Container, uint32 Slot, uint64 Into);
	/** Asks the server to move a stack to another slot (moving, adding to the same item, or swapping). */
	void MoveStack(uint64 FromContainer, uint32 FromSlot, uint64 ToContainer, uint32 ToSlot);
	/** Creative only: asks the server for a full stack of any item in a hotbar slot. */
	void CreativeTake(const FString& Item, uint32 HotbarSlot);
	void CreativePlace(const FString& Item, uint64 Container, uint32 Slot);
	/** Asks the server to move half a stack to a free slot. */
	void SplitStack(uint64 Container, uint32 Slot);
	/**
	 * Asks the server to drop one item from a hotbar slot, or the whole stack, in front of the player (Minecraft's Q).
	 * Yaw is the direction the player faces, in Unreal degrees as the controller holds it (0 along X, 90 along Y): the
	 * server reads it as 0 east (+x), 90 south (+z), and takes where the item lands from the player's saved location.
	 */
	void DropFromHotbar(uint32 Slot, bool bWholeStack, float Yaw);

	/** How many of an item the player carries (backpack and hotbar). */
	int32 CountCarried(const FString& Item) const;
	/** How many of an item one container holds. */
	int32 CountIn(uint64 Container, const FString& Item) const;

	/** Why the server refused the player's last request (a move, a craft, a bookmark), or empty once one went through. */
	const FText& GetLastRefusal() const { return LastRefusal; }
	void ClearRefusal() { LastRefusal = FText::GetEmpty(); }
	/** Remembers why the server refused a request of the local player (a move, a craft, a bookmark), for the inventory to show. */
	void NoteResult(const FReducerEventContext& Context);

	FText ItemName(const FString& Item) const;
	/** The item's icon, drawn from its voxels (a torch's flame flickers in place), or null when it has none or is not drawn yet. */
	UTexture2D* ItemIcon(const FString& Item);

	/** Fires after a container's slots changed on the server. */
	FOnVoxelContainerChanged OnContainerChanged;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void Start();
	UDbConnection* Connection() const;
	bool IsKept(uint64 Container) const { return Containers.Contains(Container); }
	/** Starts keeping a container (the player's own, or a placed block's) with the stacks it holds now, and says it changed. */
	void Keep(const FContainerType& Container);
	/** Keeps a placed block's container once both its block_container and container rows arrived, in either order. */
	void KeepBlockContainer(uint64 Container);
	void PutStack(const FItemStackType& Stack);
	void TakeStack(const FItemStackType& Stack);

	UFUNCTION()
	void HandleContainerInsert(const FEventContext& Context, const FContainerType& NewRow);

	UFUNCTION()
	void HandleBlockContainerInsert(const FEventContext& Context, const FBlockContainerType& NewRow);

	UFUNCTION()
	void HandleBlockContainerDelete(const FEventContext& Context, const FBlockContainerType& DeletedRow);

	UFUNCTION()
	void HandleStackInsert(const FEventContext& Context, const FItemStackType& NewRow);

	UFUNCTION()
	void HandleStackUpdate(const FEventContext& Context, const FItemStackType& OldRow, const FItemStackType& NewRow);

	UFUNCTION()
	void HandleStackDelete(const FEventContext& Context, const FItemStackType& DeletedRow);

	UFUNCTION()
	void HandleQuickMove(const FReducerEventContext& Context, uint64 Container, uint32 Slot);

	UFUNCTION()
	void HandleQuickMoveInto(const FReducerEventContext& Context, uint64 Container, uint32 Slot, uint64 Into);

	UFUNCTION()
	void HandleSplitStack(const FReducerEventContext& Context, uint64 Container, uint32 Slot);

	UFUNCTION()
	void HandleCreativeTake(const FReducerEventContext& Context, const FString& Item, uint32 HotbarSlot);

	UFUNCTION()
	void HandleCreativePlace(const FReducerEventContext& Context, const FString& Item, uint64 Container, uint32 Slot);

	UFUNCTION()
	void HandleDropItem(const FReducerEventContext& Context, uint64 Container, uint32 Slot, bool WholeStack, float Yaw);

	UFUNCTION()
	void HandleMoveStack(const FReducerEventContext& Context, uint64 FromContainer, uint32 FromSlot, uint64 ToContainer, uint32 ToSlot);

	FSpacetimeDBIdentity Me;
	/** The containers kept: the player's own and placed blocks'. */
	TMap<uint64, FContainerType> Containers;
	/** The player's own containers by kind. */
	TMap<EContainerKindType, uint64> Own;
	/** Placed blocks' containers by container ID: which block (block_entity) and what role. */
	TMap<uint64, FBlockContainerType> BlockContainers;
	/** Stacks by container, then slot. */
	TMap<uint64, TMap<uint32, FItemStackType>> Stacks;
	FText LastRefusal;

	UPROPERTY()
	TObjectPtr<UVoxelItemIcons> Icons;

	FDelegateHandle TablesReadyHandle;
};
