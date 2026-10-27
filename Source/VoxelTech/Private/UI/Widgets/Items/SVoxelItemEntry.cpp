#include "UI/Widgets/Items/SVoxelItemEntry.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelTooltip.h"
#include "UI/Widgets/Items/VoxelItemDragOperation.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** The refusal-colored frame of an ingredient the player does not carry enough of, drawn over the slot's edge. */
	const FSlateBrush* MissingFrameBrush()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, FVector4(0.f, 0.f, 0.f, 0.f), FVoxelTheme::RefusalText(),
			FVoxelTheme::Px(FVoxelTheme::EdgePixels));
		return &Brush;
	}
}

void SVoxelItemEntry::Construct(const FArguments& InArgs)
{
	Items = InArgs._Items;
	Item = InArgs._Item;
	CanDrag = InArgs._CanDrag;
	OnClicked = InArgs._OnClicked;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	// A tooltip given with .ToolTip(), already set by Slate, replaces the item's.
	if (!InArgs._ToolTip.IsSet())
	{
		SetToolTip(SNew(SVoxelTooltip).Items(Items).Item(Item).AnyOf(InArgs._AnyOf));
	}

	const float Side = FVoxelTheme::Px(InArgs._Big ? FVoxelTheme::OutputSlotPixels : FVoxelTheme::SlotPixels);
	const float IconSide = FVoxelTheme::Px(InArgs._Big ? FVoxelTheme::OutputIconPixels : FVoxelTheme::IconPixels);
	const TAttribute<int32> Count = InArgs._Count;
	const TAttribute<EVisibility> MissingVisibility = TAttribute<EVisibility>::CreateLambda(
		[Missing = InArgs._Missing]() { return Missing.Get() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; });
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(Side)
		.HeightOverride(Side)
		[
			SNew(SVoxelBevel)
			.Style(EVoxelBevel::Inset)
			[
				SNew(SOverlay)
				// What lights the entry sits under the item, so the icon and its count stay clear.
				+ SOverlay::Slot()
				[
					SNew(SImage)
					.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
					.ColorAndOpacity(FVoxelTheme::HoverFill())
					.Visibility_Lambda([this]() { return IsHovered() && !Item.Get().IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				]
				+ SOverlay::Slot()
				[
					SNew(SImage)
					.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
					.ColorAndOpacity(FVoxelTheme::MissingOverlay())
					.Visibility(MissingVisibility)
				]
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SImage).Image_Lambda([this, IconSide]() { return Icon.Show(Items.Get(), Item.Get(), IconSide); })
				]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)
				[
					SNew(STextBlock)
					.TextStyle(&FVoxelTheme::LabelText())
					.ColorAndOpacity(FVoxelTheme::CountText())
					.Text_Lambda([Count]() { return Count.Get() > 1 ? FText::AsNumber(Count.Get()) : FText::GetEmpty(); })
				]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)
				[
					SNew(STextBlock)
					.TextStyle(&FVoxelTheme::BodyText())
					.Text(FText::FromString(TEXT("★")))
					.Visibility(InArgs._Starred ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
				]
				+ SOverlay::Slot()
				[
					SNew(SImage)
					.Image(MissingFrameBrush())
					.Visibility(MissingVisibility)
				]
			]
		]
	];
}

FReply SVoxelItemEntry::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FString Shown = Item.Get();
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || Shown.IsEmpty())
	{
		return FReply::Unhandled();
	}
	if (CanDrag.Get())
	{
		bPressed = true;
		return FReply::Handled().CaptureMouse(SharedThis(this)).DetectDrag(SharedThis(this), EKeys::LeftMouseButton);
	}
	OnClicked.ExecuteIfBound(Shown);
	return FReply::Handled();
}

FReply SVoxelItemEntry::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	return OnMouseButtonDown(MyGeometry, MouseEvent);
}

FReply SVoxelItemEntry::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !bPressed)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	if (MyGeometry.IsUnderLocation(MouseEvent.GetScreenSpacePosition()))
	{
		OnClicked.ExecuteIfBound(Item.Get());
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SVoxelItemEntry::OnDragDetected(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	bPressed = false;
	UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	const FString Shown = Item.Get();
	if (!CanDrag.Get() || !ItemsSubsystem || Shown.IsEmpty())
	{
		return FReply::Unhandled();
	}
	// Creative gives a full stack of the player's slots; the ghost shows as many.
	const TOptional<uint64> Hotbar = ItemsSubsystem->FindContainer(EContainerKindType::Hotbar);
	const int32 FullStack = Hotbar ? ItemsSubsystem->SlotLimit(Shown, *Hotbar) : 1;
	return FReply::Handled().BeginDragDrop(FVoxelItemDragOperation::New(*this, {}, Shown, ItemsSubsystem->ItemIcon(Shown), FullStack,
		MyGeometry, MouseEvent));
}

void SVoxelItemEntry::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	bPressed = false;
	SCompoundWidget::OnMouseCaptureLost(CaptureLostEvent);
}

void SVoxelItemEntry::OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseEnter(MyGeometry, MouseEvent);
	const FString Shown = Item.Get();
	if (!Shown.IsEmpty())
	{
		OnHovered.ExecuteIfBound(Shown);
	}
}

void SVoxelItemEntry::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	SCompoundWidget::OnMouseLeave(MouseEvent);
	OnUnhovered.ExecuteIfBound();
}
