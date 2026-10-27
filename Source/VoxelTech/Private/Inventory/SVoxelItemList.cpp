#include "Inventory/SVoxelItemList.h"

#include "Algo/AllOf.h"
#include "Bookmarks/VoxelBookmarksSubsystem.h"
#include "Crafting/VoxelCraftingSubsystem.h"
#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "History/VoxelHistorySubsystem.h"
#include "Player/VoxelAbilitiesSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/Controls/SVoxelTab.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelItemList"

void SVoxelItemList::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Items = InArgs._Items;
	OnClicked = InArgs._OnClicked;
	OnRecipeClicked = InArgs._OnRecipeClicked;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, Gap)
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Inset)
			[
				SNew(SEditableTextBox)
				.Style(&FVoxelTheme::InputStyle())
				.HintText(LOCTEXT("Search", "Search... @blocks @items #tag"))
				.OnTextChanged_Lambda([this](const FText& Text) { Search(Text.ToString()); })
			]
		]
		// The entries take the height left, as many rows as fit (see Tick).
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SAssignNew(GridArea, SBox)
			.WidthOverride(FVoxelTheme::Px(FVoxelTheme::SlotPixels) * FVoxelTheme::ItemListColumns)
			.VAlign(VAlign_Top)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SAssignNew(Grid, SUniformGridPanel)
				]
				// Over the grid, so it must let the pointer through to the entries under it.
				+ SOverlay::Slot()
				[
					SAssignNew(Empty, STextBlock)
					.Visibility(EVisibility::HitTestInvisible)
					.TextStyle(&FVoxelTheme::BodyText())
					.ColorAndOpacity(FVoxelTheme::FaintText())
					.AutoWrapText(true)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Gap, 0.f, 0.f)
		[
			MakePager()
		]
	];
	// Bookmarks and history change while they are listed; the game's items stay.
	if (UVoxelBookmarksSubsystem* Bookmarks = World.IsValid() ? World->GetSubsystem<UVoxelBookmarksSubsystem>() : nullptr)
	{
		Bookmarks->OnChanged.AddSP(SharedThis(this), &SVoxelItemList::Refresh, EVoxelListSource::Bookmarks);
	}
	if (UVoxelHistorySubsystem* History = UVoxelHistorySubsystem::Of(World.Get()))
	{
		History->OnChanged.AddSP(SharedThis(this), &SVoxelItemList::Refresh, EVoxelListSource::History);
	}
	Fill();
}

void SVoxelItemList::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	const int32 Fitting = FittingRows();
	if (Fitting != Rows)
	{
		Rows = Fitting;
		Fill();
	}
}

void SVoxelItemList::Refresh(EVoxelListSource Changed)
{
	if (Source == Changed)
	{
		Fill();
	}
}

void SVoxelItemList::SetSource(EVoxelListSource NewSource)
{
	Source = NewSource;
	Page = 0;
	Fill();
}

TSharedRef<SWidget> SVoxelItemList::MakePager()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SVoxelTab).Label(LOCTEXT("Previous", "‹")).OnClicked(FSimpleDelegate::CreateLambda([this]() { Turn(-1); }))
		]
		+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::LabelText())
			.Text_Lambda([this]() { return FText::Format(LOCTEXT("Page", "{0} / {1}"), Page + 1, Pages); })
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SVoxelTab).Label(LOCTEXT("Next", "›")).OnClicked(FSimpleDelegate::CreateLambda([this]() { Turn(1); }))
		];
}

TSharedRef<SWidget> SVoxelItemList::MakeEntry(const FEntry& Entry) const
{
	const FString Recipe = Entry.Recipe;
	const FOnVoxelItemPicked Clicked = Recipe.IsEmpty()
		? OnClicked
		: FOnVoxelItemPicked::CreateLambda([OnRecipeClicked = OnRecipeClicked, Recipe](const FString&) { OnRecipeClicked.ExecuteIfBound(Recipe); });
	return SNew(SVoxelItemEntry)
		.Items(Items)
		.Item(Entry.Item)
		.Count(Entry.Count)
		.CanDrag_Lambda([WeakWorld = World, bRecipe = !Recipe.IsEmpty()]()
		{
			return !bRecipe && WeakWorld.IsValid() && WeakWorld->GetSubsystem<UVoxelAbilitiesSubsystem>()->IsCreative();
		})
		.Starred(!Recipe.IsEmpty())
		.OnClicked(Clicked)
		.OnHovered(OnHovered)
		.OnUnhovered(OnUnhovered);
}

void SVoxelItemList::Search(const FString& Text)
{
	Words.Reset();
	Tagged.Reset();
	SearchedKind.Reset();
	TArray<FString> Typed;
	Text.ParseIntoArrayWS(Typed);
	for (const FString& Word : Typed)
	{
		if (Word.StartsWith(TEXT("@")))
		{
			SearchedKind = Word.StartsWith(TEXT("@b"), ESearchCase::IgnoreCase) ? EKind::Blocks : EKind::Items;
			continue;
		}
		if (Word.StartsWith(TEXT("#")))
		{
			Tagged.Add(ItemsTagged(Word.RightChop(1)));
			continue;
		}
		Words.Add(Word);
	}
	Page = 0;
	Fill();
}

TSet<FString> SVoxelItemList::ItemsTagged(const FString& Part) const
{
	const FVoxelGameplayCore* Core = World.IsValid() ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
	TSet<FString> Found;
	if (!Core)
	{
		return Found;
	}
	for (const FVoxelTag& Each : Core->AllTags(EVoxelTagKind::Item))
	{
		if (Each.Id.Contains(Part))
		{
			Found.Append(Core->TagMembers(EVoxelTagKind::Item, Each.Id));
		}
	}
	return Found;
}

void SVoxelItemList::Turn(int32 By)
{
	Page = FMath::Clamp(Page + By, 0, Pages - 1);
	Fill();
}

void SVoxelItemList::Fill()
{
	Grid->ClearChildren();
	const TArray<FEntry> Entries = Matching();
	Empty->SetText(Entries.IsEmpty() ? EmptyText() : FText::GetEmpty());
	const int32 PerPage = FVoxelTheme::ItemListColumns * Rows;
	Pages = FMath::Max(1, FMath::DivideAndRoundUp(Entries.Num(), PerPage));
	Page = FMath::Min(Page, Pages - 1);
	const int32 First = Page * PerPage;
	for (int32 Index = First; Index < FMath::Min(Entries.Num(), First + PerPage); ++Index)
	{
		const int32 OnPage = Index - First;
		Grid->AddSlot(OnPage % FVoxelTheme::ItemListColumns, OnPage / FVoxelTheme::ItemListColumns)[MakeEntry(Entries[Index])];
	}
}

TArray<SVoxelItemList::FEntry> SVoxelItemList::Matching() const
{
	const FVoxelGameplayCore* Core = World.IsValid() ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
	if (!Core)
	{
		return {};
	}
	return Listed(*Core).FilterByPredicate([this, Core](const FEntry& Entry) { return Matches(*Core, Entry.Item); });
}

TArray<SVoxelItemList::FEntry> SVoxelItemList::Listed(const FVoxelGameplayCore& Core) const
{
	switch (Source)
	{
	case EVoxelListSource::Bookmarks:
		return Bookmarked();
	case EVoxelListSource::History:
		return Remembered();
	default:
		return EntriesOf(Core.ItemIds());
	}
}

TArray<SVoxelItemList::FEntry> SVoxelItemList::Bookmarked() const
{
	if (!World.IsValid())
	{
		return {};
	}
	const UVoxelCraftingSubsystem* Crafting = World->GetSubsystem<UVoxelCraftingSubsystem>();
	TArray<FEntry> Entries;
	for (const FBookmarkType& Bookmark : World->GetSubsystem<UVoxelBookmarksSubsystem>()->GetBookmarks())
	{
		// A recipe shows as what it makes; one the game no longer has is left out.
		const FVoxelRecipe* Recipe = Bookmark.Kind == EBookmarkKindType::Recipe ? Crafting->FindRecipe(Bookmark.Target) : nullptr;
		if (Recipe)
		{
			Entries.Add({Recipe->Result.Item, Recipe->Id, Recipe->Result.Count});
		}
		else if (Bookmark.Kind == EBookmarkKindType::Item)
		{
			Entries.Add({Bookmark.Target});
		}
	}
	return Entries;
}

TArray<SVoxelItemList::FEntry> SVoxelItemList::Remembered() const
{
	const UVoxelHistorySubsystem* History = UVoxelHistorySubsystem::Of(World.Get());
	return History ? EntriesOf(History->GetItems()) : TArray<FEntry>();
}

TArray<SVoxelItemList::FEntry> SVoxelItemList::EntriesOf(const TArray<FString>& Ids)
{
	TArray<FEntry> Entries;
	for (const FString& Id : Ids)
	{
		Entries.Add({Id});
	}
	return Entries;
}

bool SVoxelItemList::Matches(const FVoxelGameplayCore& Core, const FString& Id) const
{
	const TOptional<FVoxelItemInfo> Info = Core.Item(Id);
	if (!Info || (SearchedKind && Info->bBlock != (*SearchedKind == EKind::Blocks)))
	{
		return false;
	}
	return Algo::AllOf(Words, [&Info, &Id](const FString& Word) { return Info->Name.Contains(Word) || Id.Contains(Word); })
		&& Algo::AllOf(Tagged, [&Id](const TSet<FString>& Members) { return Members.Contains(Id); });
}

int32 SVoxelItemList::FittingRows() const
{
	const float Height = GridArea->GetTickSpaceGeometry().GetLocalSize().Y;
	return FMath::Max(1, FMath::FloorToInt32(Height / FVoxelTheme::Px(FVoxelTheme::SlotPixels)));
}

FText SVoxelItemList::EmptyText() const
{
	if (!Words.IsEmpty() || !Tagged.IsEmpty() || SearchedKind)
	{
		return LOCTEXT("NoMatch", "Nothing here matches the search.");
	}
	switch (Source)
	{
	case EVoxelListSource::Bookmarks:
		return LOCTEXT("NoBookmarks", "Point at an item and press A, or bookmark a recipe, to keep it here.");
	case EVoxelListSource::History:
		return LOCTEXT("NoHistory", "The items whose recipes (R) or uses (U) you open show here.");
	default:
		return FText::GetEmpty();
	}
}

#undef LOCTEXT_NAMESPACE
