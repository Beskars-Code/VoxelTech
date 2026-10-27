#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/GCObject.h"

class FVoxelDitherCanvas;
class UTexture2D;
struct FGeometry;

/** How a button looks: at rest, under the pointer, held down, the selected tab, unusable, or armed to throw something away. */
enum class EVoxelButtonLook : uint8
{
	Idle,
	Hover,
	Pressed,
	Active,
	Disabled,
	Danger,
};

/**
 * The UI's dithered pieces as brushes, drawn once for each size and look into small textures kept for the whole
 * game (a few kilobytes each). Draw one stretched over the element's geometry: one texel is one GUI pixel.
 */
class VOXELTECH_API FVoxelDitherBrushes : public FGCObject
{
public:
	FVoxelDitherBrushes() = default;
	/** Owns its textures and brushes; the exported class must not try to copy them. */
	FVoxelDitherBrushes(const FVoxelDitherBrushes&) = delete;
	FVoxelDitherBrushes& operator=(const FVoxelDitherBrushes&) = delete;

	static FVoxelDitherBrushes& Get();

	/** An element's size on the GUI grid. */
	static FIntPoint GuiSize(const FGeometry& Geometry);

	/**
	 * A plate: paper (PlateOpacity over the blurred world, or solid for popups, which have nothing behind them to
	 * blur), lifting to the next tone up near its top and sinking to the next one down near its bottom, with a
	 * 1-pixel edge of dots that follows the light: densest at the top-left corner, thinning out along the border.
	 */
	const FSlateBrush& Plate(FIntPoint GuiSize, bool bSolid);

	/**
	 * A raised button: one lighter tone in its top rows and one darker tone in its bottom rows, each dithered toward
	 * its own, an outline, and a light edge along its top-left; the label sits on clean paper in between.
	 */
	const FSlateBrush& Button(FIntPoint GuiSize, EVoxelButtonLook Look);

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;

private:
	const FSlateBrush& Find(uint32 Kind, FIntPoint Size, TFunctionRef<void(FVoxelDitherCanvas&)> Draw);

	TMap<uint64, TObjectPtr<UTexture2D>> Textures;
	TMap<uint64, TUniquePtr<FSlateBrush>> Brushes;
};
