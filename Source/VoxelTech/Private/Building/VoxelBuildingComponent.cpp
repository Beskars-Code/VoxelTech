#include "Building/VoxelBuildingComponent.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Creatures/VoxelCreatureActor.h"
#include "Creatures/VoxelCreaturesSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Player/VoxelAbilitiesSubsystem.h"
#include "Player/VoxelCharacter.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "Workshop/VoxelBlockScreens.h"

namespace
{
	/** While a button stays held, another break or place every this many seconds. */
	constexpr float RepeatSeconds = 0.25f;
	/** Hits on a creature come at most this often while the button stays held. */
	constexpr float AttackSeconds = 0.45f;
	constexpr int32 HotbarSlots = 9;
	/** The outline sits just outside the block, this thick, in centimeters. */
	constexpr float OutlineGrow = 0.4f;
	constexpr float OutlineThickness = 1.5f;
	/** Shares the creatures' vertex-color material: the outline is black voxels. */
	const TCHAR* OutlineMaterialPath = TEXT("/Game/Entities/M_VoxelEntity.M_VoxelEntity");

	/** The first slot of a container holding Item, or holding nothing when Item is empty; unset when none does. */
	TOptional<int32> FindSlot(const UVoxelItemsSubsystem& Items, uint64 Container, const FString& Item)
	{
		for (int32 Slot = 0; Slot < Items.ContainerSize(Container); ++Slot)
		{
			const FItemStackType* Stack = Items.StackAt(Container, Slot);
			if ((Stack ? Stack->Item : FString()) == Item)
			{
				return Slot;
			}
		}
		return {};
	}

	/** Asks the server to put Item in hotbar slot To: a full stack in creative, the backpack's stack in survival. Whether it asked. */
	bool BringToHotbar(UVoxelItemsSubsystem& Items, uint64 Hotbar, const FString& Item, int32 To, bool bCreative)
	{
		if (bCreative)
		{
			Items.CreativeTake(Item, To);
			return true;
		}
		const TOptional<uint64> Backpack = Items.FindContainer(EContainerKindType::Backpack);
		const TOptional<int32> From = Backpack ? FindSlot(Items, *Backpack, Item) : TOptional<int32>();
		if (From)
		{
			Items.MoveStack(*Backpack, *From, Hotbar, To);
		}
		return From.IsSet();
	}

	/**
	 * Walks a ray block by block (Amanatides and Woo): Cell is the block it is in,
	 * Face the side it entered that block through, Travelled how far it has gone.
	 */
	struct FBlockRay
	{
		FIntVector Cell;
		FIntVector Face = FIntVector::ZeroValue;
		double Travelled = 0.0;

		FBlockRay(const FVector& Start, const FVector& Direction)
			: Cell(FMath::FloorToInt(Start.X), FMath::FloorToInt(Start.Y), FMath::FloorToInt(Start.Z))
		{
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				Step[Axis] = static_cast<int32>(FMath::Sign(Direction[Axis]));
				Delta[Axis] = Step[Axis] == 0 ? DBL_MAX : 1.0 / FMath::Abs(Direction[Axis]);
				const double Boundary = Step[Axis] > 0 ? Cell[Axis] + 1.0 : Cell[Axis];
				Next[Axis] = Step[Axis] == 0 ? DBL_MAX : FMath::Abs(Boundary - Start[Axis]) * Delta[Axis];
			}
		}

		/** Moves into the next block along the ray. */
		void Advance()
		{
			const int32 Axis = Next.X < Next.Y ? (Next.X < Next.Z ? 0 : 2) : (Next.Y < Next.Z ? 1 : 2);
			Travelled = Next[Axis];
			Next[Axis] += Delta[Axis];
			Cell[Axis] += Step[Axis];
			Face = FIntVector::ZeroValue;
			Face[Axis] = -Step[Axis];
		}

	private:
		FIntVector Step;
		FVector Next;
		FVector Delta;
	};

	UDbConnection* ConnectionOf(const UWorld* World)
	{
		return World->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	}

	/** The way a block's face points, from its unit step out of the block (x east, y up, z south). */
	EFacingType FacingOf(const FIntVector& Face)
	{
		if (Face.Y != 0) { return Face.Y > 0 ? EFacingType::Up : EFacingType::Down; }
		if (Face.X != 0) { return Face.X > 0 ? EFacingType::East : EFacingType::West; }
		return Face.Z > 0 ? EFacingType::South : EFacingType::North;
	}

	/** Adds a box from Low to High to a mesh, each face wound both ways so it shows from any side. */
	void AddBox(const FVector& Low, const FVector& High, TArray<FVector>& Vertices, TArray<int32>& Triangles, TArray<FVector>& Normals)
	{
		const FVector Corner[2] = {Low, High};
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const int32 U = (Axis + 1) % 3;
				const int32 V = (Axis + 2) % 3;
				FVector Normal = FVector::ZeroVector;
				Normal[Axis] = Side ? 1.0 : -1.0;
				const int32 First = Vertices.Num();
				for (const FIntPoint& Step : {FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(1, 1), FIntPoint(0, 1)})
				{
					FVector Point;
					Point[Axis] = Corner[Side][Axis];
					Point[U] = Corner[Step.X][U];
					Point[V] = Corner[Step.Y][V];
					Vertices.Add(Point);
					Normals.Add(Normal);
				}
				Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3});
				Triangles.Append({First, First + 2, First + 1, First, First + 3, First + 2});
			}
		}
	}
}

UVoxelBuildingComponent::UVoxelBuildingComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UVoxelBuildingComponent::BeginPlay()
{
	Super::BeginPlay();
	BuildOutline();
}

void UVoxelBuildingComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Outline)
	{
		Outline->DestroyComponent();
	}
	Super::EndPlay(EndPlayReason);
}

void UVoxelBuildingComponent::SelectSlot(int32 Slot)
{
	SelectedSlot = FMath::Clamp(Slot, 0, HotbarSlots - 1);
}

void UVoxelBuildingComponent::CycleSlot(int32 Delta)
{
	SelectedSlot = ((SelectedSlot + Delta) % HotbarSlots + HotbarSlots) % HotbarSlots;
}

void UVoxelBuildingComponent::PickBlock()
{
	UVoxelItemsSubsystem* Items = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>();
	const TOptional<uint64> Hotbar = Items->FindContainer(EContainerKindType::Hotbar);
	const FString Item = AimedItem();
	if (!Hotbar || Item.IsEmpty())
	{
		return;
	}
	if (const TOptional<int32> Held = FindSlot(*Items, *Hotbar, Item))
	{
		SelectSlot(*Held);
		return;
	}
	const int32 To = Items->StackAt(*Hotbar, SelectedSlot) ? FindSlot(*Items, *Hotbar, FString()).Get(SelectedSlot) : SelectedSlot;
	if (BringToHotbar(*Items, *Hotbar, Item, To, GetWorld()->GetSubsystem<UVoxelAbilitiesSubsystem>()->IsCreative()))
	{
		SelectSlot(To);
	}
}

FString UVoxelBuildingComponent::AimedItem() const
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	if (!Aimed || !Core)
	{
		return FString();
	}
	// Every block variant is its own item, of the same ID (docs/blocks.md).
	return Core->Variant(GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->BlockAt(Aimed->Block));
}

void UVoxelBuildingComponent::SetBreakHeld(bool bHeld)
{
	bBreakHeld = bHeld;
	if (!bHeld)
	{
		BreakCooldown = 0.f;
		Breaking.Reset();
	}
}

void UVoxelBuildingComponent::SetPlaceHeld(bool bHeld)
{
	bPlaceHeld = bHeld;
	if (!bHeld)
	{
		PlaceCooldown = 0.f;
	}
}

float UVoxelBuildingComponent::GetBreakProgress() const
{
	return Breaking && BreakNeeds > 0.f ? FMath::Clamp(BreakSeconds / BreakNeeds, 0.f, 1.f) : 0.f;
}

void UVoxelBuildingComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	BreakCooldown = FMath::Max(0.f, BreakCooldown - DeltaTime);
	PlaceCooldown = FMath::Max(0.f, PlaceCooldown - DeltaTime);
	Aimed = Aim();
	AimedCreature = AimCreature();
	if (AimedCreature)
	{
		// The creature stands in front of whatever block the aim goes on to.
		Aimed.Reset();
		if (bBreakHeld)
		{
			Attack(*AimedCreature);
		}
	}
	ShowOutline(Aimed);
	if (!Aimed)
	{
		Breaking.Reset();
		return;
	}
	if (bBreakHeld)
	{
		Break(*Aimed, DeltaTime);
	}
	if (bPlaceHeld)
	{
		Place(*Aimed, DeltaTime);
	}
}

TOptional<UVoxelBuildingComponent::FTarget> UVoxelBuildingComponent::Aim() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	if (!Pawn || !Core || !Terrain)
	{
		return {};
	}
	// In blocks: x east, y up, z south.
	const FVector Forward = Pawn->GetControlRotation().Vector();
	const TOptional<FVoxelItemInfo> Held = HeldItem();
	const bool bFluidSources = Held && Held->bTakesFluid;
	return AimAlong(FVoxelMotion::FromUnreal(Pawn->GetPawnViewLocation()), FVector(Forward.X, Forward.Z, Forward.Y), *Core, *Terrain, bFluidSources);
}

TOptional<UVoxelBuildingComponent::FTarget> UVoxelBuildingComponent::AimAlong(const FVector& Start, const FVector& Direction,
	const FVoxelGameplayCore& Core, const UVoxelTerrainSubsystem& Terrain, bool bFluidSources) const
{
	FBlockRay Ray(Start, Direction);
	while (Ray.Travelled <= ReachBlocks)
	{
		// A plant only stops the aim where it has voxels: beside a torch, the aim goes on to the block behind.
		const FVoxelBlockInfo Block = Core.Block(Terrain.BlockAt(Ray.Cell));
		if ((Block.bTargetable || (bFluidSources && Block.bFluidSource)) && Terrain.IsAimedAt(Ray.Cell, Start, Direction))
		{
			return FTarget{Ray.Cell, Ray.Face, Ray.Travelled};
		}
		Ray.Advance();
	}
	return {};
}

TOptional<uint64> UVoxelBuildingComponent::AimCreature() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const UVoxelCreaturesSubsystem* Creatures = GetWorld()->GetSubsystem<UVoxelCreaturesSubsystem>();
	if (!Pawn || !Creatures)
	{
		return {};
	}
	const double Reach = (Aimed ? FMath::Min(Aimed->Distance, ReachBlocks) : ReachBlocks) * FVoxelTerrainCore::BlockSize;
	double Distance = 0.0;
	const AVoxelCreatureActor* Creature = Creatures->FindAimed(Pawn->GetPawnViewLocation(), Pawn->GetControlRotation().Vector(), Reach, Distance);
	return Creature ? TOptional<uint64>(Creature->GetCreatureId()) : TOptional<uint64>();
}

void UVoxelBuildingComponent::Attack(uint64 Creature)
{
	bPlacedLast = false;
	if (BreakCooldown > 0.f)
	{
		return;
	}
	// The server takes the damage and the wear from the item in hand.
	ConnectionOf(GetWorld())->Reducers->AttackCreature(Creature, static_cast<uint32>(SelectedSlot));
	BreakCooldown = AttackSeconds;
}

void UVoxelBuildingComponent::Break(const FTarget& Target, float DeltaTime)
{
	bPlacedLast = false;
	if (BreakCooldown > 0.f || !IsBreakable(Target.Block))
	{
		return;
	}
	if (GetWorld()->GetSubsystem<UVoxelAbilitiesSubsystem>()->IsCreative())
	{
		AskToBreak(Target.Block);
		return;
	}
	// A new block, or another item taken in hand, starts over. Time counts from the frame after the start, as the
	// server's does from when the start arrives: crediting the frame that started it would ask too soon on a long frame.
	if (!IsBreakingWithHeld(Target.Block))
	{
		StartBreaking(Target.Block);
	}
	else
	{
		BreakSeconds += DeltaTime;
	}
	if (IsBreakDone())
	{
		AskToBreak(Target.Block);
	}
}

bool UVoxelBuildingComponent::IsBreakable(const FIntVector& Block) const
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	return Core && Core->Block(GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->BlockAt(Block)).bTargetable;
}

bool UVoxelBuildingComponent::IsBreakingWithHeld(const FIntVector& Block) const
{
	return Breaking && *Breaking == Block && BreakingWith == HeldItemId();
}

bool UVoxelBuildingComponent::IsBreakDone() const
{
	// Below 0, the block never breaks.
	return BreakNeeds >= 0.f && BreakSeconds >= BreakNeeds;
}

void UVoxelBuildingComponent::StartBreaking(const FIntVector& Block)
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const uint16 Number = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->BlockAt(Block);
	Breaking = Block;
	BreakingWith = HeldItemId();
	BreakSeconds = 0.f;
	BreakNeeds = Core ? Core->BreakSeconds(Number, BreakingWith) : -1.f;
	bBreakDrops = !Core || Core->Harvests(Number, BreakingWith);
	// The server times the break from here, so it can refuse one asked for too soon.
	ConnectionOf(GetWorld())->Reducers->StartBreaking(Block.X, Block.Y, Block.Z);
}

void UVoxelBuildingComponent::AskToBreak(const FIntVector& Block)
{
	ConnectionOf(GetWorld())->Reducers->BreakBlock(Block.X, Block.Y, Block.Z, static_cast<uint32>(SelectedSlot));
	Breaking.Reset();
	BreakCooldown = RepeatSeconds;
}

FString UVoxelBuildingComponent::HeldItemId() const
{
	const UVoxelItemsSubsystem* Items = GetWorld()->GetSubsystem<UVoxelItemsSubsystem>();
	const TOptional<uint64> Hotbar = Items ? Items->FindContainer(EContainerKindType::Hotbar) : TOptional<uint64>();
	const FItemStackType* Stack = Hotbar ? Items->StackAt(*Hotbar, static_cast<uint32>(SelectedSlot)) : nullptr;
	return Stack ? Stack->Item : FString();
}

TOptional<FVoxelItemInfo> UVoxelBuildingComponent::HeldItem() const
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const FString Held = HeldItemId();
	return Core && !Held.IsEmpty() ? Core->Item(Held) : TOptional<FVoxelItemInfo>();
}

void UVoxelBuildingComponent::Place(const FTarget& Target, float DeltaTime)
{
	if (PlaceCooldown > 0.f)
	{
		return;
	}
	// The button then counts as let go, so nothing is placed behind the screen or as it closes.
	if (OpenAimed(Target))
	{
		SetPlaceHeld(false);
		return;
	}
	if (Target.Face == FIntVector::ZeroValue)
	{
		return;
	}
	UseHeld(Target);
	PlaceCooldown = RepeatSeconds;
	bPlacedLast = true;
}

bool UVoxelBuildingComponent::OpenAimed(const FTarget& Target)
{
	// A block that opens something (a chest, a workbench) opens on right click; crouching still places against it, as in Minecraft.
	const AVoxelCharacter* Character = Cast<AVoxelCharacter>(GetOwner());
	return !(Character && Character->IsCrouching()) && VoxelBlockScreens::Open(*this, Target.Block);
}

void UVoxelBuildingComponent::UseHeld(const FTarget& Target)
{
	// The new block (or creature, from a spawn egg, or fluid, from a bucket) goes against the face the player aims
	// at; the server decides whether it may (a torch never hangs under a block, a creature needs ground and creative
	// mode). An empty bucket takes up the fluid source aimed at itself.
	const FIntVector At = Target.Block + Target.Face;
	const uint32 Slot = static_cast<uint32>(SelectedSlot);
	const FVoxelItemInfo Held = HeldItem().Get(FVoxelItemInfo());
	URemoteReducers* Reducers = ConnectionOf(GetWorld())->Reducers;
	if (Held.bTakesFluid)
	{
		Reducers->UseBucket(Target.Block.X, Target.Block.Y, Target.Block.Z, Slot);
	}
	else if (Held.bPoursFluid)
	{
		Reducers->UseBucket(At.X, At.Y, At.Z, Slot);
	}
	else if (Held.SpawnsEntity != INDEX_NONE)
	{
		Reducers->SpawnCreature(At.X, At.Y, At.Z, Slot);
	}
	else
	{
		Reducers->PlaceBlock(At.X, At.Y, At.Z, FacingOf(Target.Face), Slot);
	}
}

void UVoxelBuildingComponent::ShowOutline(const TOptional<FTarget>& Target)
{
	if (!Outline)
	{
		return;
	}
	Outline->SetVisibility(Target.IsSet());
	if (!Target)
	{
		return;
	}
	// The box around what is aimed at: the whole block, or a plant's voxels.
	const FBox Shape = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->AimBox(Target->Block);
	const FVector Low = FVoxelMotion::ToUnreal(Shape.Min);
	const FVector High = FVoxelMotion::ToUnreal(Shape.Max);
	const FVector Size = (High - Low).GetAbs();
	if (!Size.Equals(OutlineSize))
	{
		ShapeOutline(Size);
	}
	Outline->SetWorldLocation(Low.ComponentMin(High));
}

void UVoxelBuildingComponent::BuildOutline()
{
	Outline = NewObject<UProceduralMeshComponent>(GetOwner(), TEXT("BlockOutline"));
	Outline->SetUsingAbsoluteLocation(true);
	Outline->SetUsingAbsoluteRotation(true);
	Outline->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Outline->SetCastShadow(false);
	Outline->RegisterComponent();
	Outline->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, OutlineMaterialPath));
	ShapeOutline(FVector(FVoxelTerrainCore::BlockSize));
	Outline->SetVisibility(false);
}

void UVoxelBuildingComponent::ShapeOutline(const FVector& Size)
{
	OutlineSize = Size;
	// The box spans 0 to Size from its lowest corner (Unreal's axes); one thin box per edge.
	const float Low = -OutlineGrow;
	const FVector High = Size + FVector(OutlineGrow);
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		for (int32 Edge = 0; Edge < 4; ++Edge)
		{
			FVector From;
			FVector To;
			From[Axis] = Low;
			To[Axis] = High[Axis];
			const int32 U = (Axis + 1) % 3;
			const int32 V = (Axis + 2) % 3;
			From[U] = (Edge & 1) ? High[U] - OutlineThickness : Low;
			To[U] = From[U] + OutlineThickness;
			From[V] = (Edge & 2) ? High[V] - OutlineThickness : Low;
			To[V] = From[V] + OutlineThickness;
			AddBox(From, To, Vertices, Triangles, Normals);
		}
	}
	TArray<FColor> Colors;
	Colors.Init(FColor::Black, Vertices.Num());
	Outline->CreateMeshSection(0, Vertices, Triangles, Normals, {}, Colors, {}, false);
}
