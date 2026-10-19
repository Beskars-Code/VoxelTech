#include "Inventory/SVoxelWorldStrip.h"

#include "Engine/World.h"
#include "Gameplay/VoxelGameplayCore.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Sky/VoxelSkySubsystem.h"
#include "Terrain/VoxelTerrainSubsystem.h"
#include "UI/VoxelIconsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelTooltip.h"
#include "Weather/VoxelWeatherCore.h"
#include "Weather/VoxelWeatherSubsystem.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelWorldStrip"

template <typename TSubsystem>
TSubsystem* SVoxelWorldStrip::Subsystem() const
{
	return World.IsValid() ? World->GetSubsystem<TSubsystem>() : nullptr;
}

void SVoxelWorldStrip::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	const TAttribute<TOptional<FSlateRenderTransform>> WindTurn = TAttribute<TOptional<FSlateRenderTransform>>::CreateLambda([this]()
	{
		return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(WindDegrees))));
	});
	LayOut({
		MakeValue(Clock, LOCTEXT("Time", "Time")),
		MakeWeather(),
		MakeValue(Temperature, LOCTEXT("Temperature", "Temperature")),
		MakeValue(Humidity, LOCTEXT("Humidity", "Humidity")),
		MakeValue(Wind, LOCTEXT("Wind", "Wind"), WindTurn),
	}, InArgs._Columns);
}

void SVoxelWorldStrip::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	ReadIcons();
	ReadClock();
	ReadTemperature();
	ReadHumidity();
	ReadWind();
	ReadWeather();
	ReadBiome();
}

TSharedRef<SWidget> SVoxelWorldStrip::MakeValue(FValue& Value, const FText& Name, const TAttribute<TOptional<FSlateRenderTransform>>& Turn)
{
	return SNew(SHorizontalBox)
		.Visibility_Lambda([&Value]() { return Value.Shown ? EVisibility::Visible : EVisibility::Collapsed; })
		.ToolTip(SNew(SVoxelTooltip).Text(Name))
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels), 0.f)
		[
			SNew(SImage)
			.Image_Lambda([this, &Value]() { return Value.Brush.Show(Subsystem<UVoxelIconsSubsystem>(), Value.Icon, FVoxelTheme::WorldIconScale); })
			.RenderTransform(Turn)
			.RenderTransformPivot(FVector2D(0.5f, 0.5f))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock).TextStyle(&FVoxelTheme::SmallText()).Text_Lambda([&Value]() { return Value.Text; })
		];
}

TSharedRef<SWidget> SVoxelWorldStrip::MakeWeather()
{
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	return SNew(SImage)
		.Visibility_Lambda([this]() { return WeatherIcon.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		.Image_Lambda([this]() { return WeatherBrush.Show(Subsystem<UVoxelIconsSubsystem>(), WeatherIcon, FVoxelTheme::WorldIconScale); })
		.ToolTip(SNew(SVoxelTooltip).Text_Lambda([WeakWorld]()
		{
			const UVoxelWeatherSubsystem* WeatherSubsystem = WeakWorld.IsValid() ? WeakWorld->GetSubsystem<UVoxelWeatherSubsystem>() : nullptr;
			return WeatherSubsystem ? FText::FromString(WeatherSubsystem->GetLocalWeatherName()) : FText::GetEmpty();
		}));
}

TSharedRef<SWidget> SVoxelWorldStrip::MakeBiome()
{
	return SNew(STextBlock)
		.TextStyle(&FVoxelTheme::SmallText())
		.Visibility_Lambda([this]() { return BiomeName.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		.Text_Lambda([this]() { return BiomeName; })
		.ToolTip(SNew(SVoxelTooltip).Text(LOCTEXT("Biome", "Biome")));
}

void SVoxelWorldStrip::LayOut(const TArray<TSharedRef<SWidget>>& Values, int32 Columns)
{
	const int32 PerRow = Columns > 0 ? Columns : Values.Num();
	const TSharedRef<SGridPanel> Grid = SNew(SGridPanel);
	for (int32 Index = 0; Index < Values.Num(); ++Index)
	{
		const int32 Column = Index % PerRow;
		const int32 Row = Index / PerRow;
		const FMargin Space(Column > 0 ? FVoxelTheme::Px(FVoxelTheme::GroupGapPixels) : 0.f, Row > 0 ? FVoxelTheme::Px(FVoxelTheme::GapPixels) : 0.f, 0.f, 0.f);
		// Left in its cell: a value never stretches, so a lone icon (the weather) keeps its pixels square.
		Grid->AddSlot(Column, Row).HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(Space)[Values[Index]];
	}
	// Columns given share the width, so a block of values lines up under whatever sets its width (the minimap).
	for (int32 Column = 0; Column < Columns; ++Column)
	{
		Grid->SetColumnFill(Column, 1.f);
	}
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, FVoxelTheme::Px(FVoxelTheme::GapPixels))
		[
			MakeBiome()
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Grid
		]
	];
}

void SVoxelWorldStrip::ReadIcons()
{
	if (bIconsRead)
	{
		return;
	}
	const UVoxelGameplaySubsystem* Gameplay = Subsystem<UVoxelGameplaySubsystem>();
	const FVoxelGameplayCore* Core = Gameplay ? Gameplay->GetCore() : nullptr;
	const UVoxelTerrainSubsystem* Terrain = Subsystem<UVoxelTerrainSubsystem>();
	const FString WorldType = Terrain ? Terrain->GetWorldType() : FString();
	if (!Core || WorldType.IsEmpty())
	{
		return;
	}
	const FVoxelWorldIcons Icons = Core->WorldIcons(WorldType);
	Clock.Icon = Icons.Clock;
	Temperature.Icon = Icons.Temperature;
	Humidity.Icon = Icons.Humidity;
	Wind.Icon = Icons.Wind;
	bIconsRead = true;
}

void SVoxelWorldStrip::ReadClock()
{
	const UVoxelSkySubsystem* Sky = Subsystem<UVoxelSkySubsystem>();
	Show(Clock, Sky ? Sky->GetClockMinute() : TOptional<int32>(), [](int32 Minute)
	{
		return FText::FromString(FString::Printf(TEXT("%02d:%02d"), Minute / 60, Minute % 60));
	});
}

void SVoxelWorldStrip::ReadTemperature()
{
	const UVoxelWeatherSubsystem* WeatherSubsystem = Subsystem<UVoxelWeatherSubsystem>();
	const TOptional<float> Climate = WeatherSubsystem ? WeatherSubsystem->GetLocalTemperature() : TOptional<float>();
	const TOptional<int32> Degrees = Climate ? FMath::RoundToInt32(UVoxelWeatherSubsystem::ToCelsius(*Climate)) : TOptional<int32>();
	Show(Temperature, Degrees, [](int32 Number) { return FText::Format(LOCTEXT("Celsius", "{0} °C"), Number); });
}

void SVoxelWorldStrip::ReadHumidity()
{
	const UVoxelWeatherSubsystem* WeatherSubsystem = Subsystem<UVoxelWeatherSubsystem>();
	const TOptional<float> Climate = WeatherSubsystem ? WeatherSubsystem->GetLocalHumidity() : TOptional<float>();
	const TOptional<int32> Percent = Climate ? FMath::RoundToInt32(UVoxelWeatherSubsystem::ToPercent(*Climate)) : TOptional<int32>();
	Show(Humidity, Percent, [](int32 Number) { return FText::Format(LOCTEXT("Percent", "{0}%"), Number); });
}

void SVoxelWorldStrip::ReadWind()
{
	const UVoxelWeatherSubsystem* WeatherSubsystem = Subsystem<UVoxelWeatherSubsystem>();
	const FVoxelWeatherSample* Local = WeatherSubsystem ? WeatherSubsystem->GetLocal() : nullptr;
	if (Local && !Local->Wind.IsNearlyZero())
	{
		// The sample's wind points toward east (+X) and south (+Y); north is up on screen, as on the minimap.
		WindDegrees = FMath::RadiansToDegrees(FMath::Atan2(Local->Wind.X, -Local->Wind.Y));
	}
	const TOptional<int32> Speed = Local ? FMath::RoundToInt32(Local->Wind.Size()) : TOptional<int32>();
	Show(Wind, Speed, [](int32 Number) { return FText::Format(LOCTEXT("Kmh", "{0} km/h"), Number); });
}

void SVoxelWorldStrip::ReadWeather()
{
	const UVoxelWeatherSubsystem* WeatherSubsystem = Subsystem<UVoxelWeatherSubsystem>();
	const FVoxelWeatherSample* Local = WeatherSubsystem ? WeatherSubsystem->GetLocal() : nullptr;
	const FVoxelGameplayCore* Core = Local ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
	if (!Core || Local->Weather == Weather)
	{
		return;
	}
	Weather = Local->Weather;
	WeatherIcon = Core->WeatherIcon(WeatherSubsystem->GetLocalWeatherType());
}

void SVoxelWorldStrip::ReadBiome()
{
	const UVoxelWeatherSubsystem* WeatherSubsystem = Subsystem<UVoxelWeatherSubsystem>();
	const TOptional<int32> Local = WeatherSubsystem ? WeatherSubsystem->GetLocalBiome() : TOptional<int32>();
	const UVoxelGameplaySubsystem* Gameplay = Subsystem<UVoxelGameplaySubsystem>();
	const FVoxelGameplayCore* Core = Gameplay ? Gameplay->GetCore() : nullptr;
	const UVoxelTerrainSubsystem* Terrain = Subsystem<UVoxelTerrainSubsystem>();
	if (!Local || !Core || !Terrain || Terrain->GetWorldType().IsEmpty() || *Local == Biome)
	{
		return;
	}
	Biome = *Local;
	BiomeName = FText::FromString(Core->BiomeName(Terrain->GetWorldType(), Biome));
}

void SVoxelWorldStrip::Show(FValue& Value, TOptional<int32> Number, TFunctionRef<FText(int32)> Format)
{
	if (Number == Value.Shown)
	{
		return;
	}
	Value.Shown = Number;
	Value.Text = Number ? Format(*Number) : FText::GetEmpty();
}

#undef LOCTEXT_NAMESPACE
