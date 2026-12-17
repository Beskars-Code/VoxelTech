#include "Player/SVoxelStatBars.h"

#include "Engine/World.h"
#include "Gameplay/VoxelGameplaySubsystem.h"
#include "Player/VoxelAbilitiesSubsystem.h"
#include "Player/VoxelStatsSubsystem.h"
#include "UI/VoxelIconsSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "UI/Widgets/SVoxelProgressBar.h"
#include "UI/Widgets/SVoxelTooltip.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "VoxelStatBars"

void SVoxelStatBars::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	UVoxelGameplaySubsystem* Gameplay = World.IsValid() ? World->GetSubsystem<UVoxelGameplaySubsystem>() : nullptr;
	if (Gameplay && !Gameplay->GetCore())
	{
		// Made before the server's definitions arrived (the HUD is): the bars come once they do.
		Gameplay->OnReady.AddSP(SharedThis(this), &SVoxelStatBars::Build);
		return;
	}
	Build();
}

void SVoxelStatBars::Build()
{
	for (const FVoxelStatInfo& Info : ReadStats())
	{
		Rows.AddDefaulted_GetRef().Info = Info;
	}
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	const TSharedRef<SVerticalBox> Bars = SNew(SVerticalBox)
		.Visibility_Lambda([WeakWorld]()
		{
			const UVoxelAbilitiesSubsystem* Abilities = WeakWorld.IsValid() ? WeakWorld->GetSubsystem<UVoxelAbilitiesSubsystem>() : nullptr;
			return Abilities && Abilities->IsCreative() ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;
		});
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		Bars->AddSlot().AutoHeight().Padding(0.f, Index > 0 ? FVoxelTheme::Px(FVoxelTheme::StatRowGapPixels) : 0.f, 0.f, 0.f)[MakeRow(Index)];
	}
	ChildSlot[Bars];
	if (UVoxelStatsSubsystem* Stats = StatsSubsystem())
	{
		Stats->OnStatChanged.AddSP(SharedThis(this), &SVoxelStatBars::Update);
	}
	for (const FRow& Row : Rows)
	{
		Update(Row.Info.Id);
	}
}

TArray<FVoxelStatInfo> SVoxelStatBars::ReadStats() const
{
	const FVoxelGameplayCore* Core = World.IsValid() ? World->GetSubsystem<UVoxelGameplaySubsystem>()->GetCore() : nullptr;
	return Core ? Core->Stats(Core->PlayerEntity()) : TArray<FVoxelStatInfo>();
}

UVoxelStatsSubsystem* SVoxelStatBars::StatsSubsystem() const
{
	return World.IsValid() ? World->GetSubsystem<UVoxelStatsSubsystem>() : nullptr;
}

TSharedRef<SWidget> SVoxelStatBars::MakeRow(int32 Index)
{
	const FVoxelStatInfo& Info = Rows[Index].Info;
	const TWeakObjectPtr<UWorld> WeakWorld = World;
	return SNew(SBox)
		.HeightOverride(FVoxelTheme::Px(FVoxelTheme::StatBarPixels))
		.Visibility_Lambda([this, Index]() { return Rows[Index].Value ? EVisibility::Visible : EVisibility::Collapsed; })
		.ToolTip(SNew(SVoxelTooltip).Text(FText::FromString(Info.Name)))
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SVoxelBevel)
				.Style(EVoxelBevel::Inset)
				[
					SNew(SVoxelProgressBar)
					.Color(Info.Color)
					.Thickness(FVoxelTheme::StatBarPixels - FVoxelTheme::EdgePixels * 2.f)
					.Done_Lambda([this, Index]()
					{
						const FRow& Row = Rows[Index];
						return Row.Info.Max > 0.f ? Row.Value.Get(0.f) / Row.Info.Max : 0.f;
					})
				]
			]
			// The icon at the bar's left end, inside its sunk edge, on a dark square cell so it reads over the bar's color.
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(FVoxelTheme::Px(FVoxelTheme::EdgePixels))
			[
				SNew(SBox)
				.WidthOverride(FVoxelTheme::Px(FVoxelTheme::StatBarPixels - FVoxelTheme::EdgePixels * 2.f))
				[
					SNew(SVoxelBevel)
					.Style(EVoxelBevel::Flat)
					.Fill(FVoxelTheme::StatIconWell())
					.Padding(FMargin(FVoxelTheme::Px(FVoxelTheme::StatIconInsetPixels)))
					[
						SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SNew(SImage).Image_Lambda([this, Index, WeakWorld]()
							{
								UVoxelIconsSubsystem* Icons = WeakWorld.IsValid() ? WeakWorld->GetSubsystem<UVoxelIconsSubsystem>() : nullptr;
								return Rows[Index].Icon.Show(Icons, Rows[Index].Info.Icon);
							})
						]
					]
				]
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(STextBlock).TextStyle(&FVoxelTheme::SmallText()).Text_Lambda([this, Index]() { return Rows[Index].Text; })
			]
		];
}

void SVoxelStatBars::Update(const FString& Stat)
{
	const UVoxelStatsSubsystem* Stats = StatsSubsystem();
	FRow* Row = Rows.FindByPredicate([&Stat](const FRow& Each) { return Each.Info.Id == Stat; });
	if (!Row || !Stats)
	{
		return;
	}
	Row->Value = Stats->GetValue(Stat);
	Row->Text = FText::Format(LOCTEXT("Value", "{0}/{1}"), FMath::RoundToInt32(Row->Value.Get(0.f)), FMath::RoundToInt32(Row->Info.Max));
}

#undef LOCTEXT_NAMESPACE
