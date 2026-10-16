#include "Building/VoxelBuildingComponent.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Player/VoxelAbilitiesSubsystem.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Terrain/VoxelTerrainSubsystem.h"

namespace
{
	/** How far the player reaches, in blocks. The server allows a little more for lag. */
	constexpr double ReachBlocks = 5.0;
	/** While a button stays held, another break or place every this many seconds. */
	constexpr float RepeatSeconds = 0.25f;
	constexpr int32 HotbarSlots = 9;
	/** The outline sits just outside the block, this thick, in centimeters. */
	constexpr float OutlineGrow = 0.4f;
	constexpr float OutlineThickness = 1.5f;
	/** Shares the creatures' vertex-color material: the outline is black voxels. */
	const TCHAR* OutlineMaterialPath = TEXT("/Game/Entities/M_VoxelEntity.M_VoxelEntity");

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
	return AimAlong(FVoxelMotion::FromUnreal(Pawn->GetPawnViewLocation()), FVector(Forward.X, Forward.Z, Forward.Y), *Core, *Terrain);
}

TOptional<UVoxelBuildingComponent::FTarget> UVoxelBuildingComponent::AimAlong(const FVector& Start, const FVector& Direction,
	const FVoxelGameplayCore& Core, const UVoxelTerrainSubsystem& Terrain) const
{
	FBlockRay Ray(Start, Direction);
	while (Ray.Travelled <= ReachBlocks)
	{
		// A plant only stops the aim where it has voxels: beside a torch, the aim goes on to the block behind.
		if (Core.Block(Terrain.BlockAt(Ray.Cell)).bTargetable && Terrain.IsAimedAt(Ray.Cell, Start, Direction))
		{
			return FTarget{Ray.Cell, Ray.Face};
		}
		Ray.Advance();
	}
	return {};
}

void UVoxelBuildingComponent::Break(const FTarget& Target, float DeltaTime)
{
	if (BreakCooldown > 0.f)
	{
		return;
	}
	if (GetWorld()->GetSubsystem<UVoxelAbilitiesSubsystem>()->IsCreative())
	{
		AskToBreak(Target.Block);
		return;
	}
	if (!Breaking || *Breaking != Target.Block)
	{
		StartBreaking(Target.Block);
	}
	BreakSeconds += DeltaTime;
	if (BreakNeeds >= 0.f && BreakSeconds >= BreakNeeds)
	{
		AskToBreak(Target.Block);
	}
}

void UVoxelBuildingComponent::StartBreaking(const FIntVector& Block)
{
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const UVoxelTerrainSubsystem* Terrain = GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>();
	Breaking = Block;
	BreakSeconds = 0.f;
	BreakNeeds = Core ? Core->Block(Terrain->BlockAt(Block)).Hardness : -1.f;
}

void UVoxelBuildingComponent::AskToBreak(const FIntVector& Block)
{
	ConnectionOf(GetWorld())->Reducers->BreakBlock(Block.X, Block.Y, Block.Z);
	Breaking.Reset();
	BreakCooldown = RepeatSeconds;
}

void UVoxelBuildingComponent::Place(const FTarget& Target, float DeltaTime)
{
	if (PlaceCooldown > 0.f || Target.Face == FIntVector::ZeroValue)
	{
		return;
	}
	// The new block goes against the face the player aims at; the server decides whether it may (a torch never hangs under a block).
	const FIntVector At = Target.Block + Target.Face;
	ConnectionOf(GetWorld())->Reducers->PlaceBlock(At.X, At.Y, At.Z, FacingOf(Target.Face), static_cast<uint32>(SelectedSlot));
	PlaceCooldown = RepeatSeconds;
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
