#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SLeafWidget.h"

class UTexture2D;

/**
 * One stat bar with no number (docs/design.md): how full it is reads from the bar alone. Outlined in the stat's
 * color, filled with it and gray where it is empty, rounded by light, its icon outlined in the middle. When the
 * value changes, the fill eases to it with a dithered end and a loss leaves a pale chip that dissolves
 * (FVoxelBarMotion); at rest the column the fill ends in is dithered to the exact fraction. It draws itself into a
 * small texture on the GUI grid, again only while it moves or when its size changes.
 */
class VOXELTECH_API SVoxelStatBar : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelStatBar) : _Value(1.f), _Color(FLinearColor::White), _Icon(nullptr) {}
		/** How full the bar is, from 0 to 1. */
		SLATE_ATTRIBUTE(float, Value)
		SLATE_ARGUMENT(FLinearColor, Color)
		SLATE_ATTRIBUTE(const FSlateBrush*, Icon)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	void Draw(FIntPoint Size, double Now);

	TAttribute<float> Value;
	FLinearColor Color;
	TAttribute<const FSlateBrush*> Icon;

	/** The value moved to, the fill it moved from, and when; no change seen yet while Target is below 0. */
	float Target = -1.f;
	float From = 0.f;
	double ChangedAt = -1000.0;
	/** Whether the texture shows the bar at rest since the last change. */
	bool bDrawnAtRest = false;

	TStrongObjectPtr<UTexture2D> Texture;
	FSlateBrush Brush;
};
