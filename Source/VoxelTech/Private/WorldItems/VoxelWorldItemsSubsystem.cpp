#include "WorldItems/VoxelWorldItemsSubsystem.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "ModuleBindings/Tables/WorldItemTable.g.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "WorldItems/VoxelWorldItemActor.h"
#include "WorldItems/VoxelWorldItemModel.h"

DEFINE_LOG_CATEGORY_STATIC(LogVoxelWorldItems, Log, All);

namespace
{
	/** How often the actors are brought in line with the table. */
	constexpr float SyncSeconds = 0.25f;
	/** How far from the player items are drawn, in blocks. */
	constexpr double ShowDistance = 48.0;
	/** The most items drawn at once, the nearest, so a world strewn with items stays cheap to draw. */
	constexpr int32 MostShown = 64;
	const TCHAR* EntityMaterialPath = TEXT("/Game/Entities/M_VoxelEntity.M_VoxelEntity");

	/** A stack shows one copy for a single item, two up to 16, three above. */
	int32 CopiesFor(uint32 Count)
	{
		return Count <= 1 ? 1 : Count <= 16 ? 2 : 3;
	}
}

bool UVoxelWorldItemsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelWorldItemsSubsystem::Deinitialize()
{
	RemoveActorsExcept({});
	Super::Deinitialize();
}

TStatId UVoxelWorldItemsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVoxelWorldItemsSubsystem, STATGROUP_Tickables);
}

void UVoxelWorldItemsSubsystem::Tick(float DeltaTime)
{
	SinceSync += DeltaTime;
	if (SinceSync < SyncSeconds)
	{
		return;
	}
	SinceSync = 0.f;
	Sync();
}

void UVoxelWorldItemsSubsystem::Sync()
{
	const UVoxelConnectionSubsystem* Connection = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>();
	const FVoxelGameplayCore* Core = GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
	const TOptional<FVector> Feet = PlayerPosition();
	if (!Connection->GetConnection() || !Connection->AreTablesReady() || !Core || !Feet)
	{
		return;
	}
	if (Core != ModelsCore)
	{
		RemoveActorsExcept({});
		Models.Reset();
		ModelsCore = Core;
	}
	SyncNear(*Core, GetWorld()->GetSubsystem<UVoxelTerrainSubsystem>()->GetWorldId(), *Feet);
}

void UVoxelWorldItemsSubsystem::SyncNear(const FVoxelGameplayCore& Core, uint32 WorldId, const FVector& Feet)
{
	UDbConnection* Db = GetWorld()->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>()->GetConnection();
	const auto DistanceSquared = [&Feet](const FWorldItemType& Row) { return FVector::DistSquared(FVector(Row.X, Row.Y, Row.Z), Feet); };
	TArray<FWorldItemType> Near = Db->Db->WorldItem->WorldId->Filter(WorldId);
	Near.RemoveAll([&DistanceSquared](const FWorldItemType& Row) { return DistanceSquared(Row) > ShowDistance * ShowDistance; });
	Near.Sort([&DistanceSquared](const FWorldItemType& A, const FWorldItemType& B) { return DistanceSquared(A) < DistanceSquared(B); });
	TSet<uint64> Shown;
	for (int32 Index = 0; Index < FMath::Min(Near.Num(), MostShown); ++Index)
	{
		ShowRow(Near[Index], Core);
		Shown.Add(Near[Index].Id);
	}
	RemoveActorsExcept(Shown);
}

void UVoxelWorldItemsSubsystem::ShowRow(const FWorldItemType& Row, const FVoxelGameplayCore& Core)
{
	TObjectPtr<AVoxelWorldItemActor>& Actor = Actors.FindOrAdd(Row.Id);
	if (!IsValid(Actor))
	{
		Actor = GetWorld()->SpawnActor<AVoxelWorldItemActor>(FVoxelMotion::ToUnreal(FVector(Row.X, Row.Y, Row.Z)), FRotator::ZeroRotator);
	}
	const int32 Copies = CopiesFor(Row.Count);
	if (Actor && Actor->GetShownCopies() != Copies)
	{
		// The ID spreads the items' turning and bobbing, so a pile does not move in step.
		Actor->Show(ModelOf(Core, Row.Item), GetMaterial(), Copies, static_cast<float>(Row.Id % 1000) * 0.37f);
	}
}

TOptional<uint64> UVoxelWorldItemsSubsystem::FindAimed(const FVector& From, const FVector& Direction, double Reach) const
{
	const FVector To = From + Direction * Reach;
	TOptional<uint64> Nearest;
	float NearestTime = 1.f;
	for (const TPair<uint64, TObjectPtr<AVoxelWorldItemActor>>& Pair : Actors)
	{
		// The items have no collision: their drawn copies, turning and bobbing, are the box.
		const FBox Box = IsValid(Pair.Value) ? Pair.Value->GetComponentsBoundingBox(true) : FBox(ForceInit);
		FVector Hit;
		FVector Normal;
		float Time = 1.f;
		if (Box.IsValid && FMath::LineExtentBoxIntersection(Box, From, To, FVector::ZeroVector, Hit, Normal, Time) && Time < NearestTime)
		{
			Nearest = Pair.Key;
			NearestTime = Time;
		}
	}
	return Nearest;
}

TOptional<FVector> UVoxelWorldItemsSubsystem::PlayerPosition() const
{
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	return Pawn ? FVoxelMotion::FromUnreal(Pawn->GetActorLocation()) : TOptional<FVector>();
}

const FVoxelPartMesh& UVoxelWorldItemsSubsystem::ModelOf(const FVoxelGameplayCore& Core, const FString& Item)
{
	if (const FVoxelPartMesh* Model = Models.Find(Item))
	{
		return *Model;
	}
	return Models.Add(Item, BuildWorldItemModel(Core, Item));
}

UMaterialInterface* UVoxelWorldItemsSubsystem::GetMaterial()
{
	if (Material)
	{
		return Material;
	}
	Material = LoadObject<UMaterialInterface>(nullptr, EntityMaterialPath);
	if (!Material)
	{
		UE_LOG(LogVoxelWorldItems, Error, TEXT("Missing %s. Run Tools/setup_editor_assets.py (see HOWTOSTART.md)."), EntityMaterialPath);
		Material = UMaterial::GetDefaultMaterial(MD_Surface);
	}
	return Material;
}

void UVoxelWorldItemsSubsystem::RemoveActorsExcept(const TSet<uint64>& Kept)
{
	for (auto It = Actors.CreateIterator(); It; ++It)
	{
		if (Kept.Contains(It.Key()))
		{
			continue;
		}
		if (IsValid(It.Value()))
		{
			It.Value()->Destroy();
		}
		It.RemoveCurrent();
	}
}
