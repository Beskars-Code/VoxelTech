#include "UI/Dither/VoxelDitherBrushes.h"

#include "Brushes/SlateNoResource.h"
#include "Engine/Texture2D.h"
#include "Layout/Geometry.h"
#include "UI/Dither/VoxelDitherCanvas.h"
#include "UI/VoxelTheme.h"

namespace
{
	using FCanvas = FVoxelDitherCanvas;

	bool IsBorder(FIntPoint Size, int32 X, int32 Y)
	{
		return X == 0 || Y == 0 || X == Size.X - 1 || Y == Size.Y - 1;
	}

	void DrawPlate(FCanvas& Canvas, bool bSolid)
	{
		const FIntPoint Size = Canvas.GetSize();
		const int32 Top = FMath::Min(14, Size.Y / 2);
		const int32 Bottom = FMath::Min(12, Size.Y / 2);
		const float Opacity = bSolid ? 1.f : FVoxelTheme::PlateOpacity;
		const float Reach = static_cast<float>(Size.X + Size.Y);
		for (int32 Y = 0; Y < Size.Y; Y++)
		{
			for (int32 X = 0; X < Size.X; X++)
			{
				FLinearColor Tone = FVoxelTheme::Paper();
				if (Y < Top && FCanvas::On(X, Y, 0.4f * (1.f - static_cast<float>(Y) / Top)))
				{
					Tone = FVoxelTheme::PaperLight();
				}
				else if (Y >= Size.Y - Bottom && FCanvas::On(X, Y, 0.4f * (Y - (Size.Y - Bottom) + 1) / Bottom))
				{
					Tone = FVoxelTheme::PaperDeep();
				}
				Canvas.Set(X, Y, Tone, Opacity);
				if (!IsBorder(Size, X, Y))
				{
					continue;
				}
				// The top and left face the light and get twice the dots of the bottom and right (a corner
				// belongs to the top, then the left).
				const float Facing = (Y == 0 || X == 0) ? 1.f : 0.5f;
				const float Level = Facing * (0.18f + 0.82f * FMath::Pow(1.f - (X + Y) / Reach, 1.6f));
				if (FCanvas::On(X, Y, Level))
				{
					Canvas.Set(X, Y, FVoxelTheme::Rim());
				}
			}
		}
	}

	void DrawButton(FCanvas& Canvas, EVoxelButtonLook Look)
	{
		const FIntPoint Size = Canvas.GetSize();
		FLinearColor Base = FVoxelTheme::PaperLight();
		TOptional<FLinearColor> Lift;
		TOptional<FLinearColor> Light;
		switch (Look)
		{
		case EVoxelButtonLook::Idle: Lift = FVoxelTheme::PaperLit(); Light = FVoxelTheme::Rim(); break;
		case EVoxelButtonLook::Hover: Base = FVoxelTheme::PaperLit(); Lift = FVoxelTheme::PaperBright(); Light = FVoxelTheme::Text(); break;
		case EVoxelButtonLook::Pressed: Base = FVoxelTheme::Paper(); break;
		case EVoxelButtonLook::Active: Base = FVoxelTheme::PaperLit(); break;
		case EVoxelButtonLook::Disabled: Base = FVoxelTheme::Paper(); break;
		case EVoxelButtonLook::Danger:
			Base = FVoxelTheme::DangerFill();
			Lift = FCanvas::Mix(FVoxelTheme::DangerFill(), FVoxelTheme::RefusalText(), 0.4f);
			Light = FVoxelTheme::RefusalText();
			break;
		}
		const bool bPressed = Look == EVoxelButtonLook::Pressed;
		const FLinearColor Sink = FCanvas::Mix(Base, FVoxelTheme::Outline(), 0.45f);
		static constexpr float LiftLevels[3] = { 0.7f, 0.4f, 0.15f };
		static constexpr float PressLevels[2] = { 0.7f, 0.3f };
		static constexpr float SinkLevels[2] = { 0.6f, 0.2f };
		for (int32 Y = 0; Y < Size.Y; Y++)
		{
			for (int32 X = 0; X < Size.X; X++)
			{
				const int32 Down = Y - 1;
				const int32 Up = Size.Y - 2 - Y;
				FLinearColor Tone = Base;
				if (Look == EVoxelButtonLook::Active && Down == 0)
				{
					Tone = FVoxelTheme::PaperBright();
				}
				else if (Lift && Down >= 0 && Down < 3 && FCanvas::On(X, Y, LiftLevels[Down]))
				{
					Tone = *Lift;
				}
				else if (bPressed && Down >= 0 && Down < 2 && FCanvas::On(X, Y, PressLevels[Down]))
				{
					Tone = Sink;
				}
				else if (!bPressed && Up >= 0 && Up < 2 && FCanvas::On(X, Y, SinkLevels[Up]))
				{
					Tone = Sink;
				}
				Canvas.Set(X, Y, IsBorder(Size, X, Y) ? FVoxelTheme::Outline() : Tone);
			}
		}
		if (!Light)
		{
			return;
		}
		// Where the light catches: along the top and down the left, solid at the corner and thinning out.
		for (int32 X = 1; X < Size.X - 1; X++)
		{
			if (FCanvas::On(X - 1, 0, 1.f - 0.85f * (X - 1) / FMath::Max(1, Size.X - 2)))
			{
				Canvas.Set(X, 1, *Light);
			}
		}
		for (int32 Y = 2; Y < Size.Y - 1; Y++)
		{
			if (FCanvas::On(0, Y - 2, 1.f - 0.85f * (Y - 2) / FMath::Max(1, Size.Y - 2)))
			{
				Canvas.Set(1, Y, *Light);
			}
		}
	}
}

FVoxelDitherBrushes& FVoxelDitherBrushes::Get()
{
	// Lives as long as the game, like Slate's own styles.
	static FVoxelDitherBrushes* Instance = new FVoxelDitherBrushes();
	return *Instance;
}

FIntPoint FVoxelDitherBrushes::GuiSize(const FGeometry& Geometry)
{
	const FVector2f Size = Geometry.GetLocalSize() / FVoxelTheme::Scale;
	return FIntPoint(FMath::RoundToInt32(Size.X), FMath::RoundToInt32(Size.Y));
}

const FSlateBrush& FVoxelDitherBrushes::Plate(FIntPoint GuiSize, bool bSolid)
{
	return Find(bSolid ? 1 : 0, GuiSize, [bSolid](FVoxelDitherCanvas& Canvas) { DrawPlate(Canvas, bSolid); });
}

const FSlateBrush& FVoxelDitherBrushes::Button(FIntPoint GuiSize, EVoxelButtonLook Look)
{
	return Find(2 + static_cast<uint32>(Look), GuiSize, [Look](FVoxelDitherCanvas& Canvas) { DrawButton(Canvas, Look); });
}

const FSlateBrush& FVoxelDitherBrushes::Find(uint32 Kind, FIntPoint Size, TFunctionRef<void(FVoxelDitherCanvas&)> Draw)
{
	static const FSlateNoResource Nothing;
	if (Size.X < 1 || Size.Y < 1 || Size.X > 4096 || Size.Y > 4096)
	{
		return Nothing;
	}
	const uint64 Key = (static_cast<uint64>(Kind) << 40) | (static_cast<uint64>(Size.X) << 20) | static_cast<uint64>(Size.Y);
	if (const TUniquePtr<FSlateBrush>* Found = Brushes.Find(Key))
	{
		return **Found;
	}
	FVoxelDitherCanvas Canvas(Size);
	Draw(Canvas);
	UTexture2D* Texture = Canvas.MakeTexture(TEXT("Dither"));
	if (!Texture)
	{
		return Nothing;
	}
	Textures.Add(Key, Texture);
	TUniquePtr<FSlateBrush> Brush = MakeUnique<FSlateBrush>();
	Brush->SetResourceObject(Texture);
	Brush->ImageSize = FVector2D(Size.X, Size.Y) * FVoxelTheme::Scale;
	Brush->DrawAs = ESlateBrushDrawType::Image;
	return *Brushes.Add(Key, MoveTemp(Brush));
}

void FVoxelDitherBrushes::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (TPair<uint64, TObjectPtr<UTexture2D>>& Pair : Textures)
	{
		Collector.AddReferencedObject(Pair.Value);
	}
}

FString FVoxelDitherBrushes::GetReferencerName() const
{
	return TEXT("FVoxelDitherBrushes");
}
