#include "Chat/SVoxelChatBox.h"

#include "Chat/VoxelChatSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Player/VoxelPlayerHeadsSubsystem.h"
#include "UI/VoxelScreenSubsystem.h"
#include "UI/VoxelTheme.h"
#include "UI/Widgets/SVoxelBevel.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

void SVoxelChatBox::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	Player = InArgs._Player;
	bOpen = InArgs._Open;
	const float Gap = FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels);
	TSharedRef<SVerticalBox> Inside = SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1.f).VAlign(VAlign_Bottom)
		[
			MakeLines()
		];
	if (bOpen)
	{
		Inside->AddSlot().AutoHeight().Padding(0.f, Gap, 0.f, 0.f)[InArgs._Input.Widget];
	}
	// The newest line fades last, so the plate fades with it.
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(FVoxelTheme::Px(FVoxelTheme::ChatBoxWidthPixels))
		.HeightOverride(FVoxelTheme::Px(FVoxelTheme::ChatBoxHeightPixels))
		[
			SNew(SVoxelBevel)
			.Visibility_Lambda([this]() { return Opacity(0) > 0.f ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
			.Style(EVoxelBevel::Raised)
			.Blur(true)
			.Opacity_Lambda([this]() { return Opacity(0); })
			// Inside the plate's own edge.
			.Padding(FMargin(Gap + FVoxelTheme::Px(FVoxelTheme::EdgePixels)))
			[
				Inside
			]
		]
	];
	if (bOpen)
	{
		// Scroll to the newest line once the box has its size.
		RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([WeakScroll = TWeakPtr<SScrollBox>(Scroll)](double, float)
		{
			if (const TSharedPtr<SScrollBox> Pinned = WeakScroll.Pin())
			{
				Pinned->ScrollToEnd();
			}
			return EActiveTimerReturnType::Stop;
		}));
	}
}

TSharedRef<SWidget> SVoxelChatBox::MakeLines()
{
	// Row 0 is the oldest line shown; each row reads the line it stands for every frame.
	const int32 Rows = bOpen ? FVoxelTheme::ChatHistoryLines : FVoxelTheme::ChatFeedLines;
	TSharedRef<SVerticalBox> Lines = SNew(SVerticalBox);
	for (int32 Row = 0; Row < Rows; ++Row)
	{
		Lines->AddSlot().AutoHeight()[MakeRow(Rows - 1 - Row)];
	}
	if (!bOpen)
	{
		return Lines;
	}
	return SAssignNew(Scroll, SScrollBox)
		.ScrollBarVisibility(EVisibility::Collapsed)
		+ SScrollBox::Slot()[Lines];
}

TSharedRef<SWidget> SVoxelChatBox::MakeRow(int32 FromEnd) const
{
	const TSharedRef<FSlateBrush> Head = MakeShared<FSlateBrush>();
	Head->ImageSize = FVector2D(FVoxelTheme::Px(FVoxelTheme::HeadPixels));
	auto Line = [this, FromEnd]() { return LineAt(FromEnd); };
	auto Faded = [this, FromEnd](const FLinearColor& Color) { return FSlateColor(Color.CopyWithNewOpacity(Color.A * Opacity(FromEnd))); };
	const float Space = FVoxelTheme::Px(FVoxelTheme::TextPaddingPixels);
	return SNew(SHorizontalBox)
		.Visibility_Lambda([Line]() { return Line() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0.f, Space, Space * 2.f, 0.f)
		[
			SNew(SImage)
			.Image_Lambda([this, Head, Line]() -> const FSlateBrush*
			{
				const FVoxelChatLine* Shown = Line();
				UVoxelPlayerHeadsSubsystem* Heads = World.IsValid() ? World->GetSubsystem<UVoxelPlayerHeadsSubsystem>() : nullptr;
				Head->SetResourceObject(Shown && Shown->Sender && Heads ? Heads->HeadOf(*Shown->Sender) : nullptr);
				return &Head.Get();
			})
			// A command's answer has no speaker: its head's place stays empty, so the text lines up.
			.Visibility_Lambda([Line]() { const FVoxelChatLine* Shown = Line(); return Shown && Shown->Sender ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
			.ColorAndOpacity_Lambda([Faded]() { return Faded(FLinearColor::White); })
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0.f, 0.f, Space * 2.f, 0.f)
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::BodyText())
			.Text_Lambda([Line]() { const FVoxelChatLine* Shown = Line(); return Shown ? Shown->Name : FText::GetEmpty(); })
			.Visibility_Lambda([Line]() { const FVoxelChatLine* Shown = Line(); return Shown && Shown->Sender ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
			.ColorAndOpacity_Lambda([Faded]() { return Faded(FVoxelTheme::ChatName()); })
			.ShadowColorAndOpacity_Lambda([Faded]() { return Faded(FVoxelTheme::TextShadow()).GetSpecifiedColor(); })
		]
		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			SNew(STextBlock)
			.TextStyle(&FVoxelTheme::BodyText())
			.AutoWrapText(true)
			.Text_Lambda([Line]() { const FVoxelChatLine* Shown = Line(); return Shown ? Shown->Text : FText::GetEmpty(); })
			.ColorAndOpacity_Lambda([Line, Faded]()
			{
				const FVoxelChatLine* Shown = Line();
				if (Shown && Shown->bRefused)
				{
					return Faded(FVoxelTheme::ChatRefusalText());
				}
				return Faded(Shown && Shown->Sender ? FVoxelTheme::ChatText() : FVoxelTheme::FaintText());
			})
			.ShadowColorAndOpacity_Lambda([Faded]() { return Faded(FVoxelTheme::TextShadow()).GetSpecifiedColor(); })
		];
}

const FVoxelChatLine* SVoxelChatBox::LineAt(int32 FromEnd) const
{
	const UVoxelChatSubsystem* Chat = World.IsValid() ? World->GetSubsystem<UVoxelChatSubsystem>() : nullptr;
	if (!Chat || Chat->GetLines().Num() <= FromEnd)
	{
		return nullptr;
	}
	const FVoxelChatLine& Line = Chat->GetLines()[Chat->GetLines().Num() - 1 - FromEnd];
	return bOpen || IsRecent(Line) ? &Line : nullptr;
}

bool SVoxelChatBox::IsRecent(const FVoxelChatLine& Line) const
{
	return Line.ArrivedAt && World->GetTimeSeconds() - *Line.ArrivedAt < FVoxelTheme::ChatLineSeconds;
}

void SVoxelChatBox::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	const UVoxelChatSubsystem* Chat = World.IsValid() ? World->GetSubsystem<UVoxelChatSubsystem>() : nullptr;
	const int32 Count = Chat ? Chat->GetLines().Num() : 0;
	// While open, a new line scrolls the history down to it.
	if (Scroll && Count != LinesSeen)
	{
		Scroll->ScrollToEnd();
	}
	LinesSeen = Count;
}

float SVoxelChatBox::Opacity(int32 FromEnd) const
{
	if (bOpen)
	{
		return 1.f;
	}
	const FVoxelChatLine* Line = LineAt(FromEnd);
	const bool bScreenOpen = Player.IsValid() && Player->GetSubsystem<UVoxelScreenSubsystem>()->IsOpen();
	if (!Line || bScreenOpen)
	{
		return 0.f;
	}
	const double Left = FVoxelTheme::ChatLineSeconds - (World->GetTimeSeconds() - *Line->ArrivedAt);
	return FMath::Clamp(static_cast<float>(Left), 0.f, 1.f);
}
