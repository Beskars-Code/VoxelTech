#include "UI/Widgets/SVoxelTooltip.h"

#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTagText.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelKeyHint.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelTooltip"

namespace
{
	/** What Shift adds to an item's tooltip, set from the console; read by reference, so asking every frame costs nothing. */
	FString TooltipInfo = TEXT("debug");
	FAutoConsoleVariableRef CVarTooltipInfo(
		TEXT("voxel.Ui.TooltipInfo"), TooltipInfo,
		TEXT("What an item's tooltip adds while Shift is held: debug (its ID and every item tag) or friendly (the names of its tags)."));

	bool IsDebugInfo()
	{
		return TooltipInfo == TEXT("debug");
	}

	bool IsShiftDown()
	{
		return FSlateApplication::Get().GetModifierKeys().IsShiftDown();
	}

	EVisibility ShownIf(bool bShown)
	{
		return bShown ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
	}

	FText KindOf(const FVoxelItemInfo& Info)
	{
		if (Info.Tool)
		{
			// A tool's kind, such as "pickaxe", read as "Pickaxe".
			return FText::FromString(Info.Tool->Kind.Left(1).ToUpper() + Info.Tool->Kind.RightChop(1));
		}
		if (Info.bBlock)
		{
			return LOCTEXT("Block", "Block");
		}
		return Info.WornSlot != INDEX_NONE ? LOCTEXT("Wearable", "Wearable") : LOCTEXT("Item", "Item");
	}

	/** "Harvest level 1 · 4x speed · 5 damage" and "Durability 150 / 180". */
	FText ToolLines(const FVoxelToolInfo& Tool, uint32 Wear)
	{
		return FText::Format(LOCTEXT("Tool", "Harvest level {0} · {1}x speed · {2} damage\nDurability {3} / {4}"),
			Tool.Harvest, FText::AsNumber(Tool.Speed), FText::AsNumber(Tool.Damage), Tool.UsesLeft(Wear), Tool.Durability);
	}

	/** The debug details: the item's ID, then its tags or "No tags". */
	FText DebugDetails(const FString& Item, const TArray<FVoxelTag>& Tags)
	{
		const FString Written = Tags.IsEmpty() ? TEXT("No tags") : VoxelTagText::Ids(Tags);
		return FText::FromString(Item + TEXT("\n") + Written);
	}
}

void SVoxelTooltip::Construct(const FArguments& InArgs)
{
	Items = InArgs._Items;
	Item = InArgs._Item;
	Wear = InArgs._Wear;
	Text = InArgs._Text;
	WriteTagLine(InArgs._AnyOf);
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	// The item's details and keys show only for an item.
	const TAttribute<EVisibility> ForItem = TAttribute<EVisibility>::CreateLambda([this]() { return ShownIf(!Item.Get().IsEmpty()); });
	// Read every frame the tooltip is open, so pressing or letting go of Shift shows or hides the details at once.
	const TAttribute<EVisibility> ForShift = TAttribute<EVisibility>::CreateLambda([this]() { return ShownIf(IsShiftDown() && !ShiftDetails().IsEmpty()); });
	const TAttribute<EVisibility> ForShiftHint = TAttribute<EVisibility>::CreateLambda([this]() { return ShownIf(!IsShiftDown() && !ShiftDetails().IsEmpty()); });
	// A tooltip draws in a window of its own, so there is no world behind it to blur.
	SToolTip::Construct(SToolTip::FArguments()
		.BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
		.TextMargin(FMargin(0.f))
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Raised)
			.Fill(FVoxelTheme::TooltipFill())
			.Padding(FMargin(Gap, FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels) * 2.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(this, &SVoxelTooltip::Name).TextStyle(&FVoxelTheme::BodyText())
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Visibility(ShownIf(!AnyOfDebug.IsEmpty())).Text_Lambda([this]() { return TagLine(); }).TextStyle(&FVoxelTheme::SmallText())
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, Gap)
				[
					SNew(STextBlock).Visibility(ForItem).Text(this, &SVoxelTooltip::Details).TextStyle(&FVoxelTheme::SmallText()).ColorAndOpacity(FVoxelTheme::FaintText())
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, Gap)
				[
					SNew(STextBlock).Visibility(ForShift).Text_Lambda([this]() { return ShiftDetails(); }).TextStyle(&FVoxelTheme::SmallText()).ColorAndOpacity(FVoxelTheme::FaintText())
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					.Visibility(ForItem)
					+ SHorizontalBox::Slot().AutoWidth()[SNew(SVoxelKeyHint).Key(LOCTEXT("RKey", "R")).Action(LOCTEXT("Recipes", "Recipes"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap, 0.f, 0.f, 0.f)[SNew(SVoxelKeyHint).Key(LOCTEXT("UKey", "U")).Action(LOCTEXT("Uses", "Uses"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap, 0.f, 0.f, 0.f)[SNew(SVoxelKeyHint).Key(LOCTEXT("AKey", "A")).Action(LOCTEXT("Bookmark", "Bookmark"))]
					+ SHorizontalBox::Slot().AutoWidth().Padding(Gap, 0.f, 0.f, 0.f)
					[
						SNew(SVoxelKeyHint).Visibility(ForShiftHint).Key(LOCTEXT("ShiftKey", "Shift")).Action(LOCTEXT("ShiftDetails", "Details"))
					]
				]
			]
		]);
}

bool SVoxelTooltip::IsEmpty() const
{
	return Item.Get().IsEmpty() && Text.Get().IsEmpty();
}

const FVoxelGameplayCore* SVoxelTooltip::Core() const
{
	const UWorld* World = Items.IsValid() ? Items->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
}

FText SVoxelTooltip::Name() const
{
	const FString Shown = Item.Get();
	if (Shown.IsEmpty())
	{
		return Text.Get();
	}
	return Items.IsValid() ? Items->ItemName(Shown) : FText::FromString(Shown);
}

void SVoxelTooltip::WriteTagLine(const FString& AnyOf)
{
	if (AnyOf.IsEmpty())
	{
		return;
	}
	AnyOfDebug = FText::FromString(TEXT("#") + AnyOf);
	const FVoxelGameplayCore* GameplayCore = Core();
	const TArray<FVoxelTag> Tags = GameplayCore ? GameplayCore->AllTags(EVoxelTagKind::Item) : TArray<FVoxelTag>();
	const FVoxelTag* Found = Tags.FindByPredicate([&AnyOf](const FVoxelTag& Each) { return Each.Id == AnyOf; });
	// A technical tag has no name to show, so even players read its ID.
	AnyOfFriendly = Found && !Found->Name.IsEmpty() ? FText::Format(LOCTEXT("AnyOf", "Any {0}"), FText::FromString(Found->Name)) : AnyOfDebug;
}

const FText& SVoxelTooltip::TagLine() const
{
	return IsDebugInfo() ? AnyOfDebug : AnyOfFriendly;
}

FText SVoxelTooltip::Details() const
{
	const FVoxelGameplayCore* GameplayCore = Core();
	const FString Shown = Item.Get();
	const TOptional<FVoxelItemInfo> Info = GameplayCore ? GameplayCore->Item(Shown) : TOptional<FVoxelItemInfo>();
	if (!Info)
	{
		return FText::GetEmpty();
	}
	TArray<FText> Lines{FText::Format(LOCTEXT("Details", "{0} · {1} · you carry {2}"), KindOf(*Info), Stacks(Shown, *Info), Items->CountCarried(Shown))};
	if (Info->Tool)
	{
		Lines.Add(ToolLines(*Info->Tool, Wear.Get(0)));
	}
	if (Info->FuelSeconds > 0.f)
	{
		Lines.Add(FText::Format(LOCTEXT("Fuel", "Burns {0} s as fuel"), FText::AsNumber(Info->FuelSeconds)));
	}
	return FText::Join(FText::FromString(TEXT("\n")), Lines);
}

FText SVoxelTooltip::Stacks(const FString& Shown, const FVoxelItemInfo& Info) const
{
	if (Info.Stacking == EVoxelStacking::Single)
	{
		return LOCTEXT("OnePerSlot", "one per slot");
	}
	const TOptional<uint64> Backpack = Items->FindContainer(EContainerKindType::Backpack);
	return FText::Format(LOCTEXT("StacksTo", "stacks to {0}"), Backpack ? Items->SlotLimit(Shown, *Backpack) : 0);
}

const FText& SVoxelTooltip::ShiftDetails() const
{
	ReadTags();
	return IsDebugInfo() ? TagsDebug : TagsFriendly;
}

void SVoxelTooltip::ReadTags() const
{
	const FString Shown = Item.Get();
	const FVoxelGameplayCore* GameplayCore = Core();
	// Without the core nothing is remembered, so the texts are written once it is there.
	if (Shown == TaggedItem || !GameplayCore)
	{
		return;
	}
	TaggedItem = Shown;
	const TArray<FVoxelTag> Tags = Shown.IsEmpty() ? TArray<FVoxelTag>() : GameplayCore->TagsHolding(EVoxelTagKind::Item, Shown);
	TagsDebug = Shown.IsEmpty() ? FText::GetEmpty() : DebugDetails(Shown, Tags);
	TagsFriendly = FText::FromString(VoxelTagText::Names(Tags));
}

#undef LOCTEXT_NAMESPACE
