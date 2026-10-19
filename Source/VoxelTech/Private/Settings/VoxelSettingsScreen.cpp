#include "Settings/VoxelSettingsScreen.h"

#include "Engine/LocalPlayer.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Settings/VoxelUserSettings.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/Controls/SVoxelChoice.h"
#include "UI/Widgets/Controls/SVoxelSlider.h"
#include "UI/Widgets/Controls/SVoxelTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelSettings"

namespace
{
	/** A slider's range and step. */
	struct FScale
	{
		float Min = 0.f;
		float Max = 1.f;
		float Step = 0.01f;
	};

	using FQualityGetter = int32 (UGameUserSettings::*)() const;
	using FQualitySetter = void (UGameUserSettings::*)(int32);

	UVoxelUserSettings& Settings()
	{
		return UVoxelUserSettings::Get();
	}

	/** Changes a graphics setting other than the window's, and shows it at once. */
	void ChangeGraphics(TFunctionRef<void(UVoxelUserSettings&)> Change)
	{
		Change(Settings());
		Settings().ApplyNonResolutionSettings();
	}

	/** Changes the window (its mode or size): Unreal resizes it at once. */
	void ChangeWindow(TFunctionRef<void(UVoxelUserSettings&)> Change)
	{
		Change(Settings());
		Settings().ApplySettings(false);
	}

	FText Percent(float Value)
	{
		return FText::FromString(FString::Printf(TEXT("%d%%"), FMath::RoundToInt32(Value)));
	}

	TArray<FText> OffOn()
	{
		return {LOCTEXT("Off", "Off"), LOCTEXT("On", "On")};
	}

	/** Unreal's quality levels, 0 to 4. */
	TArray<FText> QualityNames()
	{
		return {LOCTEXT("Low", "Low"), LOCTEXT("Medium", "Medium"), LOCTEXT("High", "High"), LOCTEXT("Epic", "Epic"), LOCTEXT("Cinematic", "Cinematic")};
	}

	TSharedRef<SWidget> Row(const FText& Name, const TSharedRef<SWidget>& Control)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(FVoxelTheme::Px(FVoxelTheme::SettingNamePixels))
				[
					SNew(STextBlock).TextStyle(&FVoxelTheme::BodyText()).Text(Name)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(FVoxelTheme::Px(FVoxelTheme::SettingControlPixels))[Control]
			];
	}

	/** One of Names: Get gives the one shown (any other number reads "Custom", as Unreal's mixed quality), Set takes the one picked. */
	TSharedRef<SWidget> ChoiceRow(const FText& Name, const TArray<FText>& Names, TFunction<int32()> Get, TFunction<void(int32)> Set)
	{
		return Row(Name, SNew(SVoxelChoice)
			.Value_Lambda([Names, Get]()
			{
				const int32 Index = Get();
				return Names.IsValidIndex(Index) ? Names[Index] : LOCTEXT("Custom", "Custom");
			})
			.OnStep_Lambda([Names, Get, Set](int32 Step)
			{
				const int32 Count = Names.Num();
				const int32 From = FMath::Max(0, Get());
				if (Count > 0)
				{
					Set((From + Step + Count) % Count);
				}
			}));
	}

	TSharedRef<SWidget> SliderRow(const FText& Name, const FScale& Scale, TFunction<float()> Get, TFunction<void(float)> Set, TFunction<FText(float)> Format)
	{
		return Row(Name, SNew(SVoxelSlider)
			.MinValue(Scale.Min)
			.MaxValue(Scale.Max)
			.StepSize(Scale.Step)
			.Value_Lambda([Get]() { return Get(); })
			.ValueText_Lambda([Get, Format]() { return Format(Get()); })
			.OnValueChanged_Lambda([Set](float Value) { Set(Value); }));
	}

	TSharedRef<SWidget> QualityRow(const FText& Name, FQualityGetter Get, FQualitySetter Set)
	{
		return ChoiceRow(Name, QualityNames(),
			[Get]() { return (Settings().*Get)(); },
			[Set](int32 Level) { ChangeGraphics([Set, Level](UVoxelUserSettings& Changed) { (Changed.*Set)(Level); }); });
	}

	/** One of the game's options, among Values (named by Names, in the same order). */
	template <typename TValue>
	TSharedRef<SWidget> OptionChoiceRow(const FText& Name, TValue FVoxelGameOptions::* Option, const TArray<TValue>& Values, const TArray<FText>& Names)
	{
		return ChoiceRow(Name, Names,
			[Option, Values]() { return Values.IndexOfByKey(Settings().GetOptions().*Option); },
			[Option, Values](int32 Index) { Settings().ChangeOptions([&](FVoxelGameOptions& Options) { Options.*Option = Values[Index]; }); });
	}

	TSharedRef<SWidget> OptionSliderRow(const FText& Name, float FVoxelGameOptions::* Option, const FScale& Scale, TFunction<FText(float)> Format)
	{
		return SliderRow(Name, Scale,
			[Option]() { return Settings().GetOptions().*Option; },
			[Option](float Value) { Settings().ChangeOptions([&](FVoxelGameOptions& Options) { Options.*Option = Value; }); },
			MoveTemp(Format));
	}

	TSharedRef<SWidget> WindowModeRow()
	{
		// In Unreal's order (EWindowMode): fullscreen, borderless (windowed fullscreen), windowed.
		return ChoiceRow(LOCTEXT("Display", "Display"), {LOCTEXT("Fullscreen", "Fullscreen"), LOCTEXT("Borderless", "Borderless"), LOCTEXT("Windowed", "Window")},
			[]() { return static_cast<int32>(Settings().GetFullscreenMode()); },
			[](int32 Mode) { ChangeWindow([Mode](UVoxelUserSettings& Changed) { Changed.SetFullscreenMode(EWindowMode::ConvertIntToWindowMode(Mode)); }); });
	}

	TSharedRef<SWidget> ResolutionRow()
	{
		TArray<FIntPoint> Sizes;
		UKismetSystemLibrary::GetSupportedFullscreenResolutions(Sizes);
		TArray<FText> Names;
		for (const FIntPoint& Size : Sizes)
		{
			Names.Add(FText::FromString(FString::Printf(TEXT("%d x %d"), Size.X, Size.Y)));
		}
		return ChoiceRow(LOCTEXT("Resolution", "Resolution"), Names,
			[Sizes]() { return Sizes.IndexOfByKey(Settings().GetScreenResolution()); },
			[Sizes](int32 Index) { ChangeWindow([&](UVoxelUserSettings& Changed) { Changed.SetScreenResolution(Sizes[Index]); }); });
	}

	TSharedRef<SWidget> VSyncRow()
	{
		return ChoiceRow(LOCTEXT("VSync", "VSync"), OffOn(),
			[]() { return Settings().IsVSyncEnabled() ? 1 : 0; },
			[](int32 Index) { ChangeGraphics([Index](UVoxelUserSettings& Changed) { Changed.SetVSyncEnabled(Index == 1); }); });
	}

	TSharedRef<SWidget> FrameLimitRow()
	{
		// 0 is no limit.
		const TArray<float> Limits = {30.f, 60.f, 120.f, 144.f, 165.f, 240.f, 0.f};
		TArray<FText> Names;
		for (const float Limit : Limits)
		{
			Names.Add(Limit > 0.f ? FText::AsNumber(FMath::RoundToInt32(Limit)) : LOCTEXT("Unlimited", "Unlimited"));
		}
		return ChoiceRow(LOCTEXT("FrameLimit", "Frame limit"), Names,
			[Limits]() { return Limits.IndexOfByKey(Settings().GetFrameRateLimit()); },
			[Limits](int32 Index) { ChangeGraphics([&](UVoxelUserSettings& Changed) { Changed.SetFrameRateLimit(Limits[Index]); }); });
	}

	/** The share of the screen's pixels drawn in 3D, in percent (the rest is upscaled); 0 is the project's default. */
	float RenderScale()
	{
		float Normalized = 0.f, Value = 0.f, Min = 0.f, Max = 0.f;
		Settings().GetResolutionScaleInformationEx(Normalized, Value, Min, Max);
		return Value;
	}

	TSharedRef<SWidget> RenderScaleRow()
	{
		// The project's default shows as "Default" with the handle at full scale until the player moves it.
		return SliderRow(LOCTEXT("RenderScale", "Render scale"), {50.f, 100.f, 1.f},
			[]() { return RenderScale() > 0.f ? RenderScale() : 100.f; },
			[](float Scale) { ChangeGraphics([Scale](UVoxelUserSettings& Changed) { Changed.SetResolutionScaleValueEx(Scale); }); },
			[](float Scale) { return RenderScale() > 0.f ? Percent(Scale) : LOCTEXT("Default", "Default"); });
	}

	TSharedRef<SWidget> Rows(const TArray<TSharedRef<SWidget>>& Content)
	{
		const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
		for (int32 Index = 0; Index < Content.Num(); ++Index)
		{
			Box->AddSlot().AutoHeight().Padding(0.f, Index > 0 ? FVoxelTheme::Px(FVoxelTheme::GapPixels) : 0.f, 0.f, 0.f)[Content[Index]];
		}
		return Box;
	}

	TSharedRef<SWidget> GraphicsRows()
	{
		return Rows({
			WindowModeRow(),
			ResolutionRow(),
			VSyncRow(),
			FrameLimitRow(),
			RenderScaleRow(),
			QualityRow(LOCTEXT("Quality", "Quality"), &UGameUserSettings::GetOverallScalabilityLevel, &UGameUserSettings::SetOverallScalabilityLevel),
			QualityRow(LOCTEXT("Shadows", "Shadows"), &UGameUserSettings::GetShadowQuality, &UGameUserSettings::SetShadowQuality),
			QualityRow(LOCTEXT("Lighting", "Lighting"), &UGameUserSettings::GetGlobalIlluminationQuality, &UGameUserSettings::SetGlobalIlluminationQuality),
			QualityRow(LOCTEXT("Reflections", "Reflections"), &UGameUserSettings::GetReflectionQuality, &UGameUserSettings::SetReflectionQuality),
			QualityRow(LOCTEXT("AntiAliasing", "Anti-aliasing"), &UGameUserSettings::GetAntiAliasingQuality, &UGameUserSettings::SetAntiAliasingQuality),
			QualityRow(LOCTEXT("PostProcessing", "Post processing"), &UGameUserSettings::GetPostProcessingQuality, &UGameUserSettings::SetPostProcessingQuality),
			QualityRow(LOCTEXT("Textures", "Textures"), &UGameUserSettings::GetTextureQuality, &UGameUserSettings::SetTextureQuality),
			OptionChoiceRow(LOCTEXT("FarTerrain", "Far terrain"), &FVoxelGameOptions::bFarTerrain, {false, true}, OffOn()),
			OptionChoiceRow(LOCTEXT("FarTerrainDistance", "Far terrain reach"), &FVoxelGameOptions::FarTerrainMeters, {2000, 4000, 8000, 16000, 0},
				{LOCTEXT("2km", "2 km"), LOCTEXT("4km", "4 km"), LOCTEXT("8km", "8 km"), LOCTEXT("16km", "16 km"), LOCTEXT("WholeWorld", "Whole world")}),
			OptionChoiceRow(LOCTEXT("FarTerrainDetail", "Far terrain detail"), &FVoxelGameOptions::FarTerrainPixels, {4, 3, 2},
				{LOCTEXT("Normal", "Normal"), LOCTEXT("High", "High"), LOCTEXT("Ultra", "Ultra")}),
			OptionChoiceRow(LOCTEXT("DetailDistance", "Detail distance"), &FVoxelGameOptions::DetailMeters, {192, 256, 384},
				{LOCTEXT("192m", "192 m"), LOCTEXT("256m", "256 m"), LOCTEXT("384m", "384 m")}),
			OptionChoiceRow(LOCTEXT("Effects", "Effects"), &FVoxelGameOptions::bEffects, {false, true}, OffOn()),
		});
	}

	TSharedRef<SWidget> GameRows()
	{
		return Rows({
			OptionSliderRow(LOCTEXT("FieldOfView", "Field of view"), &FVoxelGameOptions::FieldOfView, {60.f, 120.f, 1.f},
				[](float Degrees) { return FText::FromString(FString::Printf(TEXT("%d°"), FMath::RoundToInt32(Degrees))); }),
			OptionSliderRow(LOCTEXT("MouseSensitivity", "Mouse speed"), &FVoxelGameOptions::MouseSensitivity, {0.1f, 3.f, 0.05f},
				[](float Share) { return Percent(Share * 100.f); }),
			OptionChoiceRow(LOCTEXT("InvertMouse", "Invert mouse"), &FVoxelGameOptions::bInvertMouse, {false, true}, OffOn()),
			OptionSliderRow(LOCTEXT("Volume", "Volume"), &FVoxelGameOptions::Volume, {0.f, 1.f, 0.01f},
				[](float Share) { return Percent(Share * 100.f); }),
			OptionChoiceRow(LOCTEXT("BlockInfo", "Block info"), &FVoxelGameOptions::LookInfo, {FString(TEXT("debug")), FString(TEXT("friendly")), FString(TEXT("off"))},
				{LOCTEXT("Debug", "Debug"), LOCTEXT("Name", "Name"), LOCTEXT("Hidden", "Off")}),
		});
	}

	TSharedRef<SWidget> TabButton(const FText& Label, const TSharedRef<int32>& Shown, int32 Tab)
	{
		return SNew(SVoxelTab)
			.Label(Label)
			.Selected_Lambda([Shown, Tab]() { return *Shown == Tab; })
			.OnClicked(FSimpleDelegate::CreateLambda([Shown, Tab]() { *Shown = Tab; }));
	}
}

FVoxelSettingsScreen::FVoxelSettingsScreen(ULocalPlayer& InPlayer, const TSharedRef<FVoxelScreen>& InParent)
	: Player(&InPlayer)
	, Parent(InParent)
{
}

FText FVoxelSettingsScreen::GetTitle() const
{
	return LOCTEXT("Title", "Settings");
}

TSharedRef<SWidget> FVoxelSettingsScreen::BuildContent()
{
	const TSharedRef<int32> Shown = MakeShared<int32>(0);
	const TWeakPtr<FVoxelSettingsScreen> Self = StaticCastSharedRef<FVoxelSettingsScreen>(AsShared());
	const float GroupGap = FVoxelTheme::Px(FVoxelTheme::GroupGapPixels);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[TabButton(LOCTEXT("Graphics", "Graphics"), Shown, 0)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(FVoxelTheme::Px(FVoxelTheme::GapPixels), 0.f, 0.f, 0.f)[TabButton(LOCTEXT("Game", "Game"), Shown, 1)]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, GroupGap, 0.f, 0.f)
		[
			SNew(SWidgetSwitcher)
			.WidgetIndex_Lambda([Shown]() { return *Shown; })
			+ SWidgetSwitcher::Slot()[GraphicsRows()]
			+ SWidgetSwitcher::Slot()[GameRows()]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, GroupGap, 0.f, 0.f)
		[
			SNew(SVoxelTab)
			.Label(LOCTEXT("Back", "Back"))
			.OnClicked(FSimpleDelegate::CreateLambda([Self]()
			{
				if (const TSharedPtr<FVoxelSettingsScreen> Screen = Self.Pin())
				{
					Screen->Back();
				}
			}))
		];
}

bool FVoxelSettingsScreen::HandleKey(const FKey& Key)
{
	if (Key != EKeys::Escape)
	{
		return false;
	}
	Back();
	return true;
}

void FVoxelSettingsScreen::OnClosed(APlayerController& Controller)
{
	UVoxelUserSettings::Get().SaveSettings();
}

void FVoxelSettingsScreen::Back() const
{
	if (UVoxelScreenSubsystem* Screens = Player.IsValid() ? Player->GetSubsystem<UVoxelScreenSubsystem>() : nullptr)
	{
		Screens->Open(Parent, FKey());
	}
}

#undef LOCTEXT_NAMESPACE
