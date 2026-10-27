#include "Workshop/VoxelMachineSlots.h"

#include "Connection/VoxelConnectionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Inventory/VoxelItemKeys.h"
#include "Items/VoxelItemsSubsystem.h"
#include "ModuleBindings/Tables/MachineTable.g.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Items/SVoxelSlotGrid.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelProgressBar.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelMachine"

namespace
{
	/** How much of the time from From to To has passed now, from 0 to 1; 0 when To is not after From. */
	float Passed(const FSpacetimeDBTimestamp& From, const FSpacetimeDBTimestamp& To)
	{
		const double Span = (To.ToFDateTime() - From.ToFDateTime()).GetTotalSeconds();
		const double Gone = (FDateTime::UtcNow() - From.ToFDateTime()).GetTotalSeconds();
		return Span > 0.0 ? static_cast<float>(FMath::Clamp(Gone / Span, 0.0, 1.0)) : 0.f;
	}

	/** The server's machine row for a block_entity, once it exists. */
	TOptional<FMachineType> MachineRow(const UWorld* World, uint64 Entity)
	{
		const UVoxelConnectionSubsystem* Connection = World ? World->GetGameInstance()->GetSubsystem<UVoxelConnectionSubsystem>() : nullptr;
		UDbConnection* Db = Connection ? Connection->GetConnection() : nullptr;
		const FMachineType Row = Db ? Db->Db->Machine->Entity->Find(Entity) : FMachineType();
		return Row.Entity == Entity ? TOptional<FMachineType>(Row) : TOptional<FMachineType>();
	}

	/** Whether an item burns as fuel. */
	bool IsFuel(const UWorld* World, const FString& Item)
	{
		const FVoxelGameplayCore* Core = World ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
		const TOptional<FVoxelItemInfo> Info = Core ? Core->Item(Item) : TOptional<FVoxelItemInfo>();
		return Info && Info->FuelSeconds > 0.f;
	}
}

FVoxelMachineSlots::FVoxelMachineSlots(UWorld& InWorld, uint64 InEntity)
	: World(&InWorld), Items(InWorld.GetSubsystem<UVoxelItemsSubsystem>()), Entity(InEntity)
{
}

TSharedRef<SWidget> FVoxelMachineSlots::Build(const TSharedRef<FVoxelItemKeys>& Keys)
{
	const UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	Input = ItemsSubsystem ? ItemsSubsystem->FindBlockContainer(Entity, ESlotRoleType::Input) : TOptional<uint64>();
	Fuel = ItemsSubsystem ? ItemsSubsystem->FindBlockContainer(Entity, ESlotRoleType::Fuel) : TOptional<uint64>();
	Output = ItemsSubsystem ? ItemsSubsystem->FindBlockContainer(Entity, ESlotRoleType::Output) : TOptional<uint64>();
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	// The arrow and the output sit on the flame's line, between the input and the fuel.
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				BuildGrid(Keys, Input, FText::GetEmpty())
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, Gap)
			[
				BuildFlame()
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				BuildGrid(Keys, Fuel, LOCTEXT("Fuel", "Fuel"))
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FVoxelTheme::Px(FVoxelTheme::GroupGapPixels), 0.f)
		[
			BuildArrow()
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			BuildGrid(Keys, Output, FText::GetEmpty())
		];
}

TSharedRef<SWidget> FVoxelMachineSlots::BuildGrid(const TSharedRef<FVoxelItemKeys>& Keys, const TOptional<uint64>& Container, const FText& EmptyLabel) const
{
	return SNew(SVoxelSlotGrid)
		.Items(Items)
		.Container(Container)
		.EmptyLabel(EmptyLabel)
		.OnSlotHovered(FOnVoxelSlotHovered::CreateSP(Keys, &FVoxelItemKeys::PointAtSlot, Container))
		.OnSlotUnhovered(FOnVoxelSlotHovered::CreateSP(Keys, &FVoxelItemKeys::LeaveSlot));
}

TSharedRef<SWidget> FVoxelMachineSlots::BuildFlame() const
{
	// A sunk well the fuel's color fills, emptying downward as it burns.
	return SNew(SBox)
		.WidthOverride(FVoxelTheme::Px(FVoxelTheme::FlameWidthPixels))
		.HeightOverride(FVoxelTheme::Px(FVoxelTheme::FlameHeightPixels))
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Inset)
			[
				SNew(SVoxelProgressBar)
				.Orientation(Orient_Vertical)
				.Thickness(FVoxelTheme::FlameWidthPixels - FVoxelTheme::EdgePixels * 2.f)
				.Color(FVoxelTheme::Flame())
				.Done_Lambda([this]() { return FuelLeft(); })
			]
		];
}

TSharedRef<SWidget> FVoxelMachineSlots::BuildArrow() const
{
	// The crafting panel's arrow, with how far the run is under it.
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			// The words font: the title font (Silkscreen) has no arrow.
			SNew(STextBlock).TextStyle(&FVoxelTheme::BodyText()).Text(FText::FromString(TEXT("→")))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox)
			.WidthOverride(FVoxelTheme::Px(FVoxelTheme::SlotPixels))
			[
				SNew(SVoxelProgressBar).Done_Lambda([this]() { return RunDone(); })
			]
		];
}

TOptional<uint64> FVoxelMachineSlots::Into(const FItemStackType& Stack) const
{
	return Fuel && IsFuel(World.Get(), Stack.Item) ? Fuel : Input;
}

float FVoxelMachineSlots::FuelLeft() const
{
	const TOptional<FMachineType> Row = MachineRow(World.Get(), Entity);
	// Nothing burning, or done burning: an empty flame.
	const bool bBurning = Row && Row->BurnUntil.ToFDateTime() > FDateTime::UtcNow();
	return bBurning ? 1.f - Passed(Row->BurnStarted, Row->BurnUntil) : 0.f;
}

float FVoxelMachineSlots::RunDone() const
{
	const TOptional<FMachineType> Row = MachineRow(World.Get(), Entity);
	return Row && !Row->Recipe.IsEmpty() ? Passed(Row->StartedAt, Row->DoneAt) : 0.f;
}

#undef LOCTEXT_NAMESPACE
