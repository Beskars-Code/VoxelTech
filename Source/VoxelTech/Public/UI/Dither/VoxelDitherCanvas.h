#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * Pixels on the GUI grid, one per GUI pixel (FVoxelTheme::Scale screen pixels on screen), for the UI's dithered
 * pieces: plates, buttons and stat bars draw into one, which becomes a small texture drawn with nearest filtering.
 * Dither cells start at the canvas's corner, so every element of one size dithers the same way.
 */
class VOXELTECH_API FVoxelDitherCanvas
{
public:
	explicit FVoxelDitherCanvas(FIntPoint InSize);

	FIntPoint GetSize() const { return Size; }

	/** Sets a pixel, replacing what was there; Opacity from 0 to 1. */
	void Set(int32 X, int32 Y, const FLinearColor& Color, float Opacity = 1.f);

	/** Whether ordered dither (Bayer 4 or 8) draws cell (X, Y) at a level from 0 (never) to 1 (always). */
	static bool On(int32 X, int32 Y, float Level, int32 Matrix = 8);

	/** Mixes two colors as sRGB values, the way the palette is written (docs/design.md). */
	static FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float T);

	/** A new transient texture of the pixels: sRGB, nearest filtering, never streamed. */
	UTexture2D* MakeTexture(const TCHAR* Name) const;

	/** Copies the pixels into a texture of the same size that MakeTexture made. */
	void Upload(UTexture2D* Texture) const;

private:
	FIntPoint Size;
	TArray<FColor> Pixels;
};
