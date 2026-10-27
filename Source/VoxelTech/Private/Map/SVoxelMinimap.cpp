#include "Map/SVoxelMinimap.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Map/VoxelMapSubsystem.h"
#include "Player/VoxelPlayerHeadsSubsystem.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Terrain/VoxelTerrainCore.h"
#include "Textures/SlateShaderResource.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelMinimap"

namespace
{
	constexpr int32 Side = UVoxelMapSubsystem::Side;

	/** One of the two runs of texels along an axis of the map: texels First to First + Count, shown from Offset blocks on. */
	struct FRun
	{
		int32 First = 0;
		int32 Count = 0;
		int32 Offset = 0;
	};

	/** Along an axis, the map's first block is at texel Start: the texels from there to the end come first, then those before it. */
	FRun RunOf(int32 Start, int32 Index)
	{
		if (Index == 0)
		{
			return {Start, Side - Start, 0};
		}
		return {0, Start, Side - Start};
	}

	/** The arrow's corners in arrow sizes, pointing north: the tip, the right corner, the notch and the left corner. */
	const FVector2D ArrowShape[] = {FVector2D(0.0, -0.5), FVector2D(0.4, 0.5), FVector2D(0.0, 0.2), FVector2D(-0.4, 0.5)};

	/** The arrow's arrays, kept from paint to paint so drawing it allocates nothing of its own. */
	struct FArrowArrays
	{
		/** The corners on the map, the first again at the end to close the outline. */
		TArray<FVector2D> Outline;
		TArray<FSlateVertex> Vertices;
		/** The two triangles: corners 0, 1, 2 and 0, 2, 3. */
		TArray<SlateIndex> Indices = {0, 1, 2, 0, 2, 3};
	};

	/** Paints the map's layers into a widget's geometry. */
	struct FMinimapPainter
	{
		const FGeometry& Geometry;
		FSlateWindowElementList& Out;
		/** The world block at the map's north-west corner. */
		FIntPoint Corner;
		FLinearColor Tint;

		/** Slate units per block. */
		float Scale() const
		{
			return Geometry.GetLocalSize().X / Side;
		}

		/** Where a world spot (blocks: x east, z south) is, in Slate units from the map's north-west corner. */
		FVector2f ToMap(const FVector2D& Spot) const
		{
			return FVector2f(Spot.X - Corner.X, Spot.Y - Corner.Y) * Scale();
		}

		/** The texture, in up to four pieces where its texels wrap around. */
		void PaintTexture(int32 Layer, UTexture2D* Texture) const
		{
			FSlateBrush Brush;
			Brush.SetResourceObject(Texture);
			const FIntPoint Start = UVoxelMapSubsystem::TexelOf(Corner);
			for (int32 X = 0; X < 2; ++X)
			{
				for (int32 Y = 0; Y < 2; ++Y)
				{
					PaintPiece(Layer, Brush, RunOf(Start.X, X), RunOf(Start.Y, Y));
				}
			}
		}

		void PaintPiece(int32 Layer, FSlateBrush& Brush, const FRun& X, const FRun& Y) const
		{
			if (X.Count == 0 || Y.Count == 0)
			{
				return;
			}
			Brush.SetUVRegion(FBox2f(FVector2f(X.First, Y.First) / Side, FVector2f(X.First + X.Count, Y.First + Y.Count) / Side));
			const FSlateLayoutTransform At(FVector2f(X.Offset, Y.Offset) * Scale());
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(X.Count, Y.Count) * Scale(), At), &Brush, ESlateDrawEffect::None, Tint);
		}

		void PaintHead(int32 Layer, UTexture2D* Head, const FVector2D& Spot) const
		{
			const float Size = FVoxelTheme::Px(FVoxelTheme::HeadPixels);
			FSlateBrush Brush;
			Brush.SetResourceObject(Head);
			const FSlateLayoutTransform At(ToMap(Spot) - FVector2f(Size / 2.f));
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2f(Size), At), &Brush, ESlateDrawEffect::None, Tint);
		}

		/** The arrow over its outline (two layers), drawn pointing north and turned clockwise by Yaw + 90 degrees, as
		 *  Unreal's yaw 0 looks east and 90 south. */
		void PaintArrow(int32 Layer, const FVector2D& Spot, double Yaw, FArrowArrays& Arrow) const
		{
			const FVector2D Middle(ToMap(Spot));
			const double Size = FVoxelTheme::Px(FVoxelTheme::MinimapArrowPixels);
			double Sin = 0.0, Cos = 1.0;
			FMath::SinCos(&Sin, &Cos, FMath::DegreesToRadians(Yaw + 90.0));
			Arrow.Outline.Reset();
			for (const FVector2D& Point : ArrowShape)
			{
				Arrow.Outline.Add(Middle + FVector2D(Point.X * Cos - Point.Y * Sin, Point.X * Sin + Point.Y * Cos) * Size);
			}
			// Closed by a copy of the first point: adding a reference into the array it grows is not allowed.
			const FVector2D First = Arrow.Outline[0];
			Arrow.Outline.Add(First);
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Arrow.Outline, ESlateDrawEffect::None,
				FVoxelTheme::MinimapArrowOutline() * Tint, true, FVoxelTheme::Px(FVoxelTheme::EdgePixels));
			PaintFilled(Layer + 1, Arrow);
		}

		/** The arrow's corners filled as two triangles in its color. */
		void PaintFilled(int32 Layer, FArrowArrays& Arrow) const
		{
			const FSlateResourceHandle& Handle = FCoreStyle::Get().GetBrush("GenericWhiteBox")->GetRenderingResource();
			const FSlateShaderResourceProxy* Proxy = Handle.GetResourceProxy();
			if (!Proxy)
			{
				return;
			}
			// Every vertex samples the middle of the white image, wherever the brush sits in its atlas.
			const FVector2f White = Proxy->StartUV + Proxy->SizeUV * 0.5f;
			const FColor Color = (FVoxelTheme::MinimapArrow() * Tint).ToFColor(true);
			Arrow.Vertices.Reset();
			for (int32 Index = 0; Index + 1 < Arrow.Outline.Num(); ++Index)
			{
				Arrow.Vertices.Add(FSlateVertex::Make(Geometry.GetAccumulatedRenderTransform(), FVector2f(Arrow.Outline[Index]), White, Color));
			}
			FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Arrow.Vertices, Arrow.Indices, nullptr, 0, 0);
		}
	};

	/** The map inside the frame: the land, other players' heads, and the player's arrow. */
	class SVoxelMinimapView : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVoxelMinimapView) {}
			SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
			SLATE_ARGUMENT(TWeakObjectPtr<ULocalPlayer>, Player)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			World = InArgs._World;
			Player = InArgs._Player;
			// Heads standing on the map's edge show only their part inside.
			SetClipping(EWidgetClipping::ClipToBounds);
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(FVoxelTheme::Px(FVoxelTheme::MinimapPixels));
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			const UVoxelMapSubsystem* Map = World.IsValid() ? World->GetSubsystem<UVoxelMapSubsystem>() : nullptr;
			if (!Map || !Map->GetTexture() || !Map->GetCorner())
			{
				return LayerId;
			}
			const FMinimapPainter Painter{AllottedGeometry, OutDrawElements, *Map->GetCorner(), InWidgetStyle.GetColorAndOpacityTint()};
			Painter.PaintTexture(LayerId, Map->GetTexture());
			PaintOthers(Painter, *Map, LayerId + 1);
			PaintSelf(Painter, LayerId + 2);
			return LayerId + 3;
		}

	private:
		/** Other online players' heads where the server last saw them, when that is on the map. */
		void PaintOthers(const FMinimapPainter& Painter, const UVoxelMapSubsystem& Map, int32 Layer) const
		{
			UVoxelPlayerHeadsSubsystem* Heads = World->GetSubsystem<UVoxelPlayerHeadsSubsystem>();
			const FBox2D Shown(FVector2D(Painter.Corner), FVector2D(Painter.Corner + FIntPoint(Side)));
			for (const FVoxelMapPlayer& Other : Map.GetOtherPlayers())
			{
				UTexture2D* Head = Heads ? Heads->HeadOf(Other.Identity) : nullptr;
				if (Head && Shown.IsInside(Other.Position))
				{
					Painter.PaintHead(Layer, Head, Other.Position);
				}
			}
		}

		/** The local player's arrow where their character stands, turned the way the camera looks. */
		void PaintSelf(const FMinimapPainter& Painter, int32 Layer) const
		{
			const APlayerController* Controller = Player.IsValid() && World.IsValid() ? Player->GetPlayerController(World.Get()) : nullptr;
			const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
			if (!Pawn || !Controller->PlayerCameraManager)
			{
				return;
			}
			const FVector Feet = Pawn->GetActorLocation() / FVoxelTerrainCore::BlockSize;
			Painter.PaintArrow(Layer, FVector2D(Feet.X, Feet.Y), Controller->PlayerCameraManager->GetCameraRotation().Yaw, Arrow);
		}

		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ULocalPlayer> Player;
		mutable FArrowArrays Arrow;
	};
}

void SVoxelMinimap::Construct(const FArguments& InArgs)
{
	// The fill under the map is what shows where no land is loaded: the map's texels are see-through there.
	ChildSlot
	[
		SNew(SVoxelBevel)
		.Visibility(EVisibility::HitTestInvisible)
		.Blur(true)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage)
				.Image(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
				.ColorAndOpacity(FVoxelTheme::MinimapUnknown())
			]
			+ SOverlay::Slot()
			[
				SNew(SVoxelMinimapView)
				.World(InArgs._World)
				.Player(InArgs._Player)
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Top)
			.Padding(0.f, FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels), 0.f, 0.f)
			[
				SNew(STextBlock)
				// Outlined: it reads over any land color.
				.TextStyle(&FVoxelTheme::OutlinedLabelText())
				.Text(LOCTEXT("North", "N"))
			]
		]
	];
}

#undef LOCTEXT_NAMESPACE
