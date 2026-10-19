#pragma once

#include "CoreMinimal.h"
#include "UI/Widgets/VoxelIconBrush.h"
#include "Widgets/SCompoundWidget.h"

class UWorld;

/**
 * The world around the player: the biome's name on its own line over the values, then the time of day, the weather, the temperature, the humidity and the wind, each a pixel
 * icon with its value and its name as the tooltip (the world's definition names the icons, each weather type its own;
 * the wind's icon turns to where the wind blows, north up like the minimap). A value not known yet stays hidden. Laid
 * out on one row (the inventory, over the player's picture) or in columns filling its width (the HUD, under the
 * minimap). Each frame reads the clock and the weather at the camera once, and makes a text again only when the
 * minute, the whole degree, percent or km/h, the weather type or the biome changed.
 */
class VOXELTECH_API SVoxelWorldStrip : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVoxelWorldStrip) : _Columns(0) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		/** Values per row, the columns sharing the width given; 0 keeps every value on one row at its own width. */
		SLATE_ARGUMENT(int32, Columns)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	/** A value with its icon, hidden while Shown is unset. */
	struct FValue
	{
		FString Icon;
		FVoxelIconBrush Brush;
		/** The whole number the text shows (the minute of the day, the degrees, the percent, the km/h). */
		TOptional<int32> Shown;
		FText Text;
	};

	/** An icon and the value after it, named by the tooltip; Turn rotates the icon about its middle. */
	TSharedRef<SWidget> MakeValue(FValue& Value, const FText& Name, const TAttribute<TOptional<FSlateRenderTransform>>& Turn = {});
	TSharedRef<SWidget> MakeWeather();
	/** The biome's name, a word where the rest are numbers: biomes have no icons. */
	TSharedRef<SWidget> MakeBiome();
	/** Puts the biome's line over the values, and the values in a grid, Columns per row (all on one row for 0). */
	void LayOut(const TArray<TSharedRef<SWidget>>& Values, int32 Columns);
	/** Takes the world's icons, once the server's definitions and the world shown are known. */
	void ReadIcons();
	void ReadClock();
	/** Rounded to whole degrees Celsius. */
	void ReadTemperature();
	/** Rounded to a whole percent. */
	void ReadHumidity();
	/** The wind's speed in whole km/h, and the way it blows for its icon. */
	void ReadWind();
	/** Looks the weather's icon up again only when the weather type at the camera changed. */
	void ReadWeather();
	/** Looks the biome's name up again only when the biome at the camera changed. */
	void ReadBiome();
	/** Shows Number in Value, making its text again only when the number changed. */
	static void Show(FValue& Value, TOptional<int32> Number, TFunctionRef<FText(int32)> Format);
	/** The world's subsystem of that class, or null once the world is gone. */
	template <typename TSubsystem>
	TSubsystem* Subsystem() const;

	TWeakObjectPtr<UWorld> World;
	bool bIconsRead = false;
	FValue Clock;
	FValue Temperature;
	FValue Humidity;
	FValue Wind;
	/** Degrees clockwise from north toward which the wind blows; its icon, drawn pointing up, turns by them. */
	float WindDegrees = 0.f;
	/** The weather type at the camera (its index in the weather's types), INDEX_NONE until known. */
	int32 Weather = INDEX_NONE;
	FString WeatherIcon;
	FVoxelIconBrush WeatherBrush;
	/** The biome at the camera, INDEX_NONE until known. */
	int32 Biome = INDEX_NONE;
	FText BiomeName;
};
