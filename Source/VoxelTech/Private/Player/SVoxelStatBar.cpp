#include "Player/SVoxelStatBar.h"

#include "Engine/Texture2D.h"
#include "Rendering/DrawElements.h"
#include "UI/Dither/VoxelBarMotion.h"
#include "UI/Dither/VoxelDitherBrushes.h"
#include "UI/Dither/VoxelDitherCanvas.h"
#include "UI/VoxelTheme.h"

namespace
{
	using FCanvas = FVoxelDitherCanvas;

	/** Rounded by light: a lighter top row, a darker bottom row, the rows beside them dithered halfway toward those. */
	FLinearColor Rounded(const FLinearColor& Base, int32 X, int32 Y, int32 Rows)
	{
		if (Y == 0)
		{
			return FCanvas::Mix(Base, FLinearColor::White, 0.3f);
		}
		if (Y == Rows - 1)
		{
			return FCanvas::Mix(Base, FLinearColor::Black, 0.3f);
		}
		if (Y == 1 && FCanvas::On(X, Y, 0.5f))
		{
			return FCanvas::Mix(Base, FLinearColor::White, 0.15f);
		}
		if (Y == Rows - 2 && FCanvas::On(X, Y, 0.5f))
		{
			return FCanvas::Mix(Base, FLinearColor::Black, 0.15f);
		}
		return Base;
	}

	void DrawBar(FCanvas& Canvas, const FLinearColor& Color, const FVoxelBarMotion& Motion)
	{
		const FIntPoint Size = Canvas.GetSize();
		const int32 Columns = Size.X - 2;
		const int32 Rows = Size.Y - 2;
		const float End = Motion.Fill * Columns;
		const float ChipEnd = Motion.Chip * Columns;
		const FLinearColor Pale = FCanvas::Mix(Color, FLinearColor::White, 0.55f);
		const FLinearColor Lit = FCanvas::Mix(Color, FLinearColor::White, 0.6f);
		for (int32 X = 0; X < Size.X; X++)
		{
			Canvas.Set(X, 0, Color);
			Canvas.Set(X, Size.Y - 1, Color);
		}
		for (int32 Y = 1; Y < Size.Y - 1; Y++)
		{
			Canvas.Set(0, Y, Color);
			Canvas.Set(Size.X - 1, Y, Color);
		}
		for (int32 X = 0; X < Columns; X++)
		{
			// How much of this column the fill covers, softened over Soft columns while the bar moves.
			const float Cover = FMath::Clamp((End - X - 0.5f) / Motion.Soft + 0.5f, 0.f, 1.f);
			const bool bLeadingEdge = Motion.Soft < 1.5f && X == FMath::FloorToInt32(End - 1.f);
			for (int32 Y = 0; Y < Rows; Y++)
			{
				FLinearColor Pixel = Rounded(FVoxelTheme::EmptyBar(), X, Y, Rows);
				if (FCanvas::On(X, Y, Cover))
				{
					Pixel = bLeadingEdge ? Lit : Rounded(Color, X, Y, Rows);
				}
				else if (X < ChipEnd && FCanvas::On(X, Y, Motion.ChipLevel))
				{
					Pixel = Pale;
				}
				Canvas.Set(X + 1, Y + 1, Pixel);
			}
		}
	}
}

void SVoxelStatBar::Construct(const FArguments& InArgs)
{
	Value = InArgs._Value;
	Color = InArgs._Color;
	Icon = InArgs._Icon;
}

FVector2D SVoxelStatBar::ComputeDesiredSize(float) const
{
	return FVector2D(0.f, FVoxelTheme::Px(FVoxelTheme::StatBarPixels));
}

void SVoxelStatBar::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	const float Now = FMath::Clamp(Value.Get(), 0.f, 1.f);
	if (Target < 0.f)
	{
		Target = Now;
		From = Now;
	}
	else if (!FMath::IsNearlyEqual(Now, Target))
	{
		// A change while the bar still moves starts from where it is now, so it never jumps.
		From = FVoxelBarMotion::At(Target, From, static_cast<float>(InCurrentTime - ChangedAt)).Fill;
		Target = Now;
		ChangedAt = InCurrentTime;
		bDrawnAtRest = false;
	}
	const FIntPoint Size = FVoxelDitherBrushes::GuiSize(AllottedGeometry);
	const bool bMoving = InCurrentTime - ChangedAt < FVoxelBarMotion::Duration;
	const bool bResized = !Texture || Texture->GetSizeX() != Size.X || Texture->GetSizeY() != Size.Y;
	if (Size.X >= 3 && Size.Y >= 3 && (bMoving || bResized || !bDrawnAtRest))
	{
		Draw(Size, InCurrentTime);
		bDrawnAtRest = !bMoving;
	}
}

void SVoxelStatBar::Draw(FIntPoint Size, double Now)
{
	FVoxelDitherCanvas Canvas(Size);
	DrawBar(Canvas, Color, FVoxelBarMotion::At(Target, From, static_cast<float>(Now - ChangedAt)));
	if (Texture && Texture->GetSizeX() == Size.X && Texture->GetSizeY() == Size.Y)
	{
		Canvas.Upload(Texture.Get());
		return;
	}
	Texture.Reset(Canvas.MakeTexture(TEXT("StatBar")));
	Brush.SetResourceObject(Texture.Get());
	Brush.ImageSize = FVector2D(Size.X, Size.Y) * FVoxelTheme::Scale;
	Brush.DrawAs = ESlateBrushDrawType::Image;
}

int32 SVoxelStatBar::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!Texture)
	{
		return LayerId;
	}
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &Brush, ESlateDrawEffect::None, Tint);
	const FSlateBrush* IconBrush = Icon.Get();
	if (!IconBrush || IconBrush->GetResourceObject() == nullptr)
	{
		return LayerId;
	}
	// The icon in the middle, on the GUI grid, outlined like the stat icons need on a bar of their own color: the
	// icon's shape in the outline color, one GUI pixel off on each side, under the icon itself.
	const FVector2f IconSize = FVector2f(IconBrush->ImageSize);
	const FVector2f Size = AllottedGeometry.GetLocalSize();
	const float Pixel = FVoxelTheme::Px(1.f);
	const FVector2f At(FMath::RoundToFloat((Size.X - IconSize.X) / 2.f / Pixel) * Pixel, FMath::RoundToFloat((Size.Y - IconSize.Y) / 2.f / Pixel) * Pixel);
	const FLinearColor Shape = FVoxelTheme::Outline() * Tint;
	for (const FVector2f Offset : { FVector2f(-Pixel, 0.f), FVector2f(Pixel, 0.f), FVector2f(0.f, -Pixel), FVector2f(0.f, Pixel) })
	{
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(IconSize, FSlateLayoutTransform(At + Offset)), IconBrush,
			ESlateDrawEffect::None, Shape);
	}
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(IconSize, FSlateLayoutTransform(At)), IconBrush,
		ESlateDrawEffect::None, Tint);
	return LayerId + 2;
}
