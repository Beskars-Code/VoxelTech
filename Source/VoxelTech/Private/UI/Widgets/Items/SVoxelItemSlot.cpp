#include "UI/Widgets/Items/SVoxelItemSlot.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelProgressBar.h"
#include "UI/Widgets/SVoxelTooltip.h"
#include "UI/Widgets/Items/VoxelItemDragOperation.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** The white frame of the selected slot, like the HUD hotbar's slot in hand, drawn over the slot's edge. */
	/** The tool an item is, or unset for an item that is not a tool. */
	TOptional<FVoxelToolInfo> ToolOf(const UVoxelItemsSubsystem& Items, const FString& Item)
	{
		const FVoxelGameplayCore* Core = Items.GetWorld()->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore();
		const TOptional<FVoxelItemInfo> Info = Core ? Core->Item(Item) : TOptional<FVoxelItemInfo>();
		return Info ? Info->Tool : TOptional<FVoxelToolInfo>();
	}

	const FSlateBrush* SelectedFrameBrush()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, FVector4(0.f, 0.f, 0.f, 0.f), FVoxelTheme::SelectedFrame(),
			FVoxelTheme::Px(FVoxelTheme::SelectedFramePixels));
		return &Brush;
	}

}

void SVoxelItemSlot::Construct(const FArguments& InArgs)
{
	Items = InArgs._Items;
	Container = InArgs._Container;
	Slot = InArgs._Slot;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	OnClicked = InArgs._OnClicked;
	SetToolTip(SNew(SVoxelTooltip).Items(Items).Item(this, &SVoxelItemSlot::CurrentItem).Wear(this, &SVoxelItemSlot::CurrentWear));

	const float Side = FVoxelTheme::Px(FVoxelTheme::SlotPixels);
	const float Edge = FVoxelTheme::Px(FVoxelTheme::EdgePixels);
	const TAttribute<bool> Selected = InArgs._Selected;
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(Side)
		.HeightOverride(Side)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SVoxelBevel)
				.Style(EVoxelBevel::Inset)
				[
					SNew(SOverlay)
					// What lights the slot sits under the item, so the icon and its count stay clear.
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
						.ColorAndOpacity(FVoxelTheme::SelectedFill())
						.Visibility_Lambda([Selected]() { return Selected.Get() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
						.ColorAndOpacity(FVoxelTheme::HoverFill())
						.Visibility(this, &SVoxelItemSlot::HoverVisibility)
					]
					+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(InArgs._EmptyLabel)
						.TextStyle(&FVoxelTheme::TinyText())
						.ColorAndOpacity(FVoxelTheme::FaintText())
						.Visibility(this, &SVoxelItemSlot::EmptyLabelVisibility)
					]
					+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(Edge, 0.f, 0.f, 0.f)
					[
						SNew(STextBlock)
						.Text(InArgs._CornerLabel)
						.TextStyle(&FVoxelTheme::TinyText())
						.ColorAndOpacity(FVoxelTheme::FaintText())
						.Visibility(InArgs._CornerLabel.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
					]
					+ SOverlay::Slot()
					[
						BuildStack()
					]
				]
			]
			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image(SelectedFrameBrush())
				.Visibility_Lambda([Selected]() { return Selected.Get() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
			]
		]
	];
}

TSharedRef<SWidget> SVoxelItemSlot::BuildStack()
{
	// The icon and count dim together while the stack is dragged away.
	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
		.Padding(0.f)
		.Visibility(EVisibility::HitTestInvisible)
		.ColorAndOpacity_Lambda([this]() { return FLinearColor::White.CopyWithNewOpacity(IsDragSource() ? FVoxelTheme::DraggedOpacity : 1.f); })
		[
			SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SImage).Image(this, &SVoxelItemSlot::IconBrush)
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::DurabilityInsetPixels))
			[
				BuildDurability()
			]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)
			[
				SNew(STextBlock)
				.Text(this, &SVoxelItemSlot::CountText)
				.TextStyle(&FVoxelTheme::LabelText())
				.ColorAndOpacity(FVoxelTheme::CountText())
			]
		];
}

TSharedRef<SWidget> SVoxelItemSlot::BuildDurability()
{
	// Like Minecraft's: a dark track over the bottom of the icon, its top row green while new and red when nearly spent.
	return SNew(SBox)
		.WidthOverride(FVoxelTheme::Px(FVoxelTheme::DurabilityWidthPixels))
		.HeightOverride(FVoxelTheme::Px(FVoxelTheme::DurabilityTrackPixels))
		.Visibility_Lambda([this]() { return DurabilityLeft() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage).Image(FCoreStyle::Get().GetBrush("GenericWhiteBox")).ColorAndOpacity(FVoxelTheme::DurabilityTrack())
			]
			+ SOverlay::Slot().VAlign(VAlign_Top)
			[
				SNew(SVoxelProgressBar)
				.Thickness(FVoxelTheme::DurabilityLinePixels)
				.Done_Lambda([this]() { return DurabilityLeft().Get(1.f); })
				.Color_Lambda([this]()
				{
					return FLinearColor::LerpUsingHSV(FVoxelTheme::DurabilityWorn(), FVoxelTheme::DurabilityNew(), DurabilityLeft().Get(1.f));
				})
			]
		];
}

FReply SVoxelItemSlot::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FKey Button = MouseEvent.GetEffectingButton();
	if (Button == EKeys::RightMouseButton)
	{
		Split();
		return FReply::Handled();
	}
	if (Button != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	// A click moves the stack when the button comes up; moving the pointer far enough first drags it instead.
	bPressed = CurrentStack() != nullptr;
	return bPressed ? FReply::Handled().DetectDrag(SharedThis(this), EKeys::LeftMouseButton) : FReply::Handled();
}

FReply SVoxelItemSlot::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return OnMouseButtonDown(MyGeometry, MouseEvent);
}

FReply SVoxelItemSlot::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !bPressed)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	Click();
	return FReply::Handled();
}

FReply SVoxelItemSlot::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	bPressed = false;
	const TOptional<uint64> Id = Container.Get();
	const FItemStackType* Stack = CurrentStack();
	if (!Stack || !Id)
	{
		return FReply::Unhandled();
	}
	UTexture2D* StackIcon = Items.IsValid() ? Items->ItemIcon(Stack->Item) : nullptr;
	return FReply::Handled().BeginDragDrop(FVoxelItemDragOperation::New(*this, FVoxelItemDragSource{*Id, Slot}, Stack->Item, StackIcon, Stack->Count,
		MyGeometry, MouseEvent));
}

void SVoxelItemSlot::OnDragEnter(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	bDragOver = DragDropEvent.GetOperationAs<FVoxelItemDragOperation>().IsValid();
}

void SVoxelItemSlot::OnDragLeave(const FDragDropEvent& DragDropEvent)
{
	bDragOver = false;
}

FReply SVoxelItemSlot::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	bDragOver = false;
	const TSharedPtr<FVoxelItemDragOperation> Drag = DragDropEvent.GetOperationAs<FVoxelItemDragOperation>();
	const TOptional<uint64> Id = Container.Get();
	if (!Drag || !Id)
	{
		return FReply::Unhandled();
	}
	UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	if (ItemsSubsystem && !Drag->IsFrom(Id, Slot))
	{
		// The server moves, merges or swaps the stacks, or refuses; the slots follow its rows.
		Drag->DropInto(*ItemsSubsystem, *Id, Slot);
	}
	OnHovered.ExecuteIfBound();
	return FReply::Handled();
}

const FItemStackType* SVoxelItemSlot::CurrentStack() const
{
	const TOptional<uint64> Id = Container.Get();
	const UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	return Id && ItemsSubsystem ? ItemsSubsystem->StackAt(*Id, Slot) : nullptr;
}

FString SVoxelItemSlot::CurrentItem() const
{
	const FItemStackType* Stack = CurrentStack();
	return Stack ? Stack->Item : FString();
}

const FSlateBrush* SVoxelItemSlot::IconBrush() const
{
	return Icon.Show(Items.Get(), CurrentItem(), FVoxelTheme::Px(FVoxelTheme::IconPixels));
}

FText SVoxelItemSlot::CountText() const
{
	const FItemStackType* Stack = CurrentStack();
	return Stack && Stack->Count > 1 ? FText::AsNumber(Stack->Count) : FText::GetEmpty();
}

uint32 SVoxelItemSlot::CurrentWear() const
{
	const FItemStackType* Stack = CurrentStack();
	return Stack ? Stack->Wear : 0;
}

TOptional<float> SVoxelItemSlot::DurabilityLeft() const
{
	// Most stacks are not worn: those never ask the definitions.
	const FItemStackType* Stack = CurrentStack();
	if (!Stack || Stack->Wear == 0)
	{
		return {};
	}
	const TOptional<FVoxelToolInfo> Tool = ToolOf(*Items, Stack->Item);
	return Tool && Tool->Durability > 0 ? TOptional<float>(static_cast<float>(Tool->UsesLeft(Stack->Wear)) / Tool->Durability) : TOptional<float>();
}

EVisibility SVoxelItemSlot::EmptyLabelVisibility() const
{
	return CurrentItem().IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

EVisibility SVoxelItemSlot::HoverVisibility() const
{
	// While a stack is dragged, Slate stops telling slots the pointer came in or left: the drop target highlights instead.
	const bool bHighlight = FSlateApplication::Get().IsDragDropping() ? bDragOver && !IsDragSource() : IsHovered();
	return bHighlight ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
}

bool SVoxelItemSlot::IsDragSource() const
{
	const TSharedPtr<FDragDropOperation> Drag = FSlateApplication::Get().GetDragDroppingContent();
	return Drag && Drag->IsOfType<FVoxelItemDragOperation>() && StaticCastSharedPtr<FVoxelItemDragOperation>(Drag)->IsFrom(Container.Get(), Slot);
}

void SVoxelItemSlot::Click() const
{
	const TOptional<uint64> Id = Container.Get();
	UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	if (!Id || !ItemsSubsystem || !CurrentStack())
	{
		return;
	}
	if (OnClicked.IsBound())
	{
		OnClicked.Execute();
		return;
	}
	ItemsSubsystem->QuickMove(*Id, Slot);
}

void SVoxelItemSlot::Split() const
{
	const TOptional<uint64> Id = Container.Get();
	const FItemStackType* Stack = CurrentStack();
	UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	if (Id && ItemsSubsystem && Stack && Stack->Count > 1)
	{
		ItemsSubsystem->SplitStack(*Id, Slot);
	}
}

void SVoxelItemSlot::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);
	OnHovered.ExecuteIfBound();
}

void SVoxelItemSlot::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseLeave(MouseEvent);
	bPressed = false;
	OnUnhovered.ExecuteIfBound();
}
