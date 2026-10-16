#include "UI/VoxelLoadingScreenSubsystem.h"

#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelPanel.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelLoadingScreen"

namespace
{
	/** Above the game's screens, so nothing shows through while the world is empty. */
	constexpr int32 LoadingLayer = 100;
	constexpr float FadeSeconds = 0.6f;
	constexpr float BarPixels = 160.f;
	constexpr float BarHeightPixels = 8.f;

	using EStage = FVoxelTerrainLoad::EStage;

	/** The full-window cover: a backdrop with a framed status panel in the middle. */
	class SVoxelLoadingScreen : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVoxelLoadingScreen) {}
			SLATE_ARGUMENT(TWeakObjectPtr<UVoxelTerrainSubsystem>, Terrain)
			SLATE_EVENT(FSimpleDelegate, OnFaded)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Terrain = InArgs._Terrain;
			OnFaded = InArgs._OnFaded;
			const FSlateBrush* White = FCoreStyle::Get().GetBrush("GenericWhiteBox");
			const float Gap = FVoxelTheme::Px(FVoxelTheme::GapPixels);
			ChildSlot
			[
				SNew(SBorder)
				.BorderImage(White)
				.BorderBackgroundColor(FVoxelTheme::LoadingBackdrop())
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SVoxelPanel)
					.Title(LOCTEXT("Title", "VoxelTech"))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock)
							.Text(this, &SVoxelLoadingScreen::Status)
							.TextStyle(&FVoxelTheme::BodyText())
							.WrapTextAt(FVoxelTheme::Px(BarPixels))
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, Gap, 0.f, 0.f)
						[
							SNew(SVoxelBevel)
							.Style(EVoxelBevel::Inset)
							[
								SNew(SBox)
								.WidthOverride(FVoxelTheme::Px(BarPixels))
								.HeightOverride(FVoxelTheme::Px(BarHeightPixels))
								.HAlign(HAlign_Left)
								[
									SNew(SBox)
									.WidthOverride(this, &SVoxelLoadingScreen::FilledWidth)
									[
										SNew(SImage).Image(White).ColorAndOpacity(FVoxelTheme::ProgressFill())
									]
								]
							]
						]
					]
				]
			];
			RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SVoxelLoadingScreen::Advance));
		}

	private:
		FVoxelTerrainLoad Load() const
		{
			const UVoxelTerrainSubsystem* Subsystem = Terrain.Get();
			return Subsystem ? Subsystem->GetLoad() : FVoxelTerrainLoad();
		}

		FText Status() const
		{
			const FVoxelTerrainLoad Current = Load();
			switch (Current.Stage)
			{
			case EStage::Connecting:
				return Current.Problem.IsEmpty() ? LOCTEXT("Connecting", "Connecting to the server...") : Current.Problem;
			case EStage::Loading:
				return FText::Format(LOCTEXT("Loading", "Loading the world... {0}%"), FText::AsNumber(FMath::FloorToInt(Current.Progress * 100.f)));
			case EStage::WaitingForSpawn:
			case EStage::Failed:
				return Current.Problem;
			case EStage::Ready:
				return LOCTEXT("Ready", "Ready.");
			}
			return FText::GetEmpty();
		}

		FOptionalSize FilledWidth() const
		{
			return FVoxelTheme::Px(BarPixels) * FMath::Clamp(Load().Progress, 0.f, 1.f);
		}

		/** Starts fading once the player stands at spawn, and reports when the fade is over. */
		EActiveTimerReturnType Advance(double CurrentTime, float DeltaTime)
		{
			if (FadeStarted < 0.0)
			{
				FadeStarted = Load().Stage == EStage::Ready ? CurrentTime : -1.0;
				return EActiveTimerReturnType::Continue;
			}
			const float Faded = static_cast<float>((CurrentTime - FadeStarted) / FadeSeconds);
			SetRenderOpacity(FMath::Clamp(1.f - Faded, 0.f, 1.f));
			if (Faded < 1.f)
			{
				return EActiveTimerReturnType::Continue;
			}
			OnFaded.ExecuteIfBound();
			return EActiveTimerReturnType::Stop;
		}

		TWeakObjectPtr<UVoxelTerrainSubsystem> Terrain;
		FSimpleDelegate OnFaded;
		double FadeStarted = -1.0;
	};
}

bool UVoxelLoadingScreenSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UVoxelLoadingScreenSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	UGameViewportClient* Viewport = InWorld.GetGameViewport();
	if (!Viewport)
	{
		return;
	}
	Overlay = SNew(SVoxelLoadingScreen)
		.Terrain(InWorld.GetSubsystem<UVoxelTerrainSubsystem>())
		.OnFaded(FSimpleDelegate::CreateUObject(this, &UVoxelLoadingScreenSubsystem::Remove));
	Viewport->AddViewportWidgetContent(Overlay.ToSharedRef(), LoadingLayer);
}

void UVoxelLoadingScreenSubsystem::Remove()
{
	UWorld* World = GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (Viewport && Overlay)
	{
		Viewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
	}
	Overlay.Reset();
}

void UVoxelLoadingScreenSubsystem::Deinitialize()
{
	Remove();
	Super::Deinitialize();
}

#undef LOCTEXT_NAMESPACE
