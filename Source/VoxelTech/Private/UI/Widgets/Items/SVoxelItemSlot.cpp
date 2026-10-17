#include "UI/Widgets/Items/SVoxelItemSlot.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Items/VoxelItemsSubsystem.h"
#include "Styling/CoreStyle.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelTooltip.h"
#include "UI/Widgets/Items/VoxelItemDragOperation.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	/** The white frame of the selected slot, like the HUD hotbar's slot in hand, drawn over the slot's edge. */
	const FSlateBrush* SelectedFrameBrush()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, FVector4(0.f, 0.f, 0.f, 0.f), FVoxelTheme::SelectedFrame(),
			FVoxelTheme::Px(FVoxelTheme::SelectedFramePixels));
		return &Brush;
	}

	/** A slot's size on screen per Slate unit of a window's own drawing, such as the drag ghost's. */
	float ScreenScale(const SWidget& Widget, const FGeometry& Geometry)
	{
		const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Widget.AsShared());
		const float Dpi = Window && Window->GetNativeWindow() ? Window->GetNativeWindow()->GetDPIScaleFactor() : 1.f;
		return Geometry.Scale / (FSlateApplication::Get().GetApplicationScale() * Dpi);
	}
}

void SVoxelItemSlot::Construct(const FArguments& InArgs)
{
	Items = InArgs._Items;
	Container = InArgs._Container;
	Slot = InArgs._Slot;
	OnHovered = InArgs._OnHovered;
	OnUnhovered = InArgs._OnUnhovered;
	SetToolTip(SNew(SVoxelTooltip).Items(Items).Item(this, &SVoxelItemSlot::CurrentItem));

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
					+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(InArgs._EmptyLabel)
						.TextStyle(&FVoxelTheme::SmallText())
						.ColorAndOpacity(FVoxelTheme::FaintText())
						.Visibility(this, &SVoxelItemSlot::EmptyLabelVisibility)
					]
					+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(Edge, 0.f, 0.f, 0.f)
					[
						SNew(STextBlock)
						.Text(InArgs._CornerLabel)
						.TextStyle(&FVoxelTheme::SmallText())
						.ColorAndOpacity(FVoxelTheme::FaintText())
						.Visibility(InArgs._CornerLabel.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
					]
					+ SOverlay::Slot()
					[
						BuildStack()
					]
					+ SOverlay::Slot()
					[
						SNew(SImage)
						.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
						.ColorAndOpacity(FVoxelTheme::HoverOverlay())
						.Visibility(this, &SVoxelItemSlot::HoverVisibility)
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
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom)
			[
				SNew(STextBlock)
				.Text(this, &SVoxelItemSlot::CountText)
				.TextStyle(&FVoxelTheme::BodyText())
				.ColorAndOpacity(FVoxelTheme::CountText())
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
	QuickMove();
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
	return FReply::Handled().BeginDragDrop(FVoxelItemDragOperation::New(*Id, Slot, Stack->Item, StackIcon, Stack->Count,
		FVector2D(MouseEvent.GetScreenSpacePosition()), FVector2D(MyGeometry.GetAbsolutePosition()), ScreenScale(*this, MyGeometry)));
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
	if (ItemsSubsystem && !Drag->IsFrom(Id, Slot) && Drag->IsStillThere(*ItemsSubsystem))
	{
		// The server moves, merges or swaps the stacks, or refuses; the slots follow its rows.
		ItemsSubsystem->MoveStack(Drag->Container, Drag->Slot, *Id, Slot);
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

void SVoxelItemSlot::QuickMove() const
{
	const TOptional<uint64> Id = Container.Get();
	UVoxelItemsSubsystem* ItemsSubsystem = Items.Get();
	if (Id && ItemsSubsystem && CurrentStack())
	{
		ItemsSubsystem->QuickMove(*Id, Slot);
	}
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
