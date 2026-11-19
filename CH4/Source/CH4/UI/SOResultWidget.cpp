// SOResultWidget.cpp

#include "UI/SOResultWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "Player/Controller/SOPlayerController.h"
#include "Rendering/DrawElements.h"
#include "Tests/Network/NetworkTestSessionSubsystem.h"
#include "UI/SOUIStyle.h"

namespace SOResultUI
{
	UTextBlock* ResultText(UWidgetTree* Tree, const FText& Text, int32 Size, const FLinearColor& Color, ETextJustify::Type Justify = ETextJustify::Center)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Block->SetText(Text);
		Block->SetFont(SOUI::MakeFont(Size));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetShadowColorAndOpacity(FLinearColor::Transparent);
		Block->SetJustification(Justify);
		return Block;
	}

	FText ResultTime(float Seconds)
	{
		const int32 Total = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FText::FromString(FString::Printf(TEXT("%d:%02d"), Total / 60, Total % 60));
	}

	FText ResultMeters(float Centimeters)
	{
		return FText::Format(NSLOCTEXT("SOResult", "Meters", "{0}m"), FText::AsNumber(FMath::Max(0, FMath::RoundToInt(Centimeters / 100.f))));
	}

	// 종이 위 칸 (조금 진한 종이색, 둥근 모서리)
	UBorder* ResultCell(UWidgetTree* Tree, const FMargin& Padding)
	{
		UBorder* Cell = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Cell->SetBrush(SOUI::MakeBrush(SOUI::PaperPressed, SOUI::InkSoft, 1.f, 8.f));
		Cell->SetPadding(Padding);
		return Cell;
	}
}
using namespace SOResultUI;

// ── 높이 그래프 ────────────────────────────────────────────────────────────

void USOHeightGraphWidget::SetLines(const TArray<FSOResultLine>& InLines, float InMaxTime, float InMaxRise)
{
	Lines = InLines;
	MaxTime = FMath::Max(InMaxTime, 1.f);
	MaxRise = FMath::Max(InMaxRise, 100.f);
}

int32 USOHeightGraphWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	const FVector2f Size = FVector2f(AllottedGeometry.GetLocalSize());
	if (Size.X <= 4.f || Size.Y <= 4.f)
	{
		return LayerId;
	}
	const FPaintGeometry Paint = AllottedGeometry.ToPaintGeometry();

	// 모눈 (노트 칸처럼 옅게)
	const FLinearColor GridColor = SOUI::Ink.CopyWithNewOpacity(0.12f);
	constexpr int32 GridX = 8;
	constexpr int32 GridY = 4;
	for (int32 i = 0; i <= GridX; ++i)
	{
		const float X = Size.X * i / GridX;
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, Paint, TArray<FVector2f>{ FVector2f(X, 0.f), FVector2f(X, Size.Y) },
			ESlateDrawEffect::None, GridColor, true, 1.f);
	}
	for (int32 i = 0; i <= GridY; ++i)
	{
		const float Y = Size.Y * i / GridY;
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, Paint, TArray<FVector2f>{ FVector2f(0.f, Y), FVector2f(Size.X, Y) },
			ESlateDrawEffect::None, GridColor, true, 1.f);
	}

	// 플레이어마다 꺾은선 + 끝점
	constexpr float Inset = 4.f;
	const FVector2f Area(Size.X - Inset * 2.f, Size.Y - Inset * 2.f);
	for (const FSOResultLine& Line : Lines)
	{
		if (Line.Points.Num() < 1)
		{
			continue;
		}
		TArray<FVector2f> Screen;
		Screen.Reserve(Line.Points.Num());
		for (const FVector2f& Point : Line.Points)
		{
			const float X = Inset + Area.X * FMath::Clamp(Point.X / MaxTime, 0.f, 1.f);
			const float Y = Inset + Area.Y * (1.f - FMath::Clamp(Point.Y / MaxRise, 0.f, 1.f));
			Screen.Add(FVector2f(X, Y));
		}
		if (Screen.Num() >= 2)
		{
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, Paint, Screen, ESlateDrawEffect::None, Line.Color, true, 2.5f);
		}

		// 끝점: 작은 사각 점 (선 두 개로 굵게)
		const FVector2f End = Screen.Last();
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, Paint,
			TArray<FVector2f>{ End - FVector2f(3.5f, 0.f), End + FVector2f(3.5f, 0.f) }, ESlateDrawEffect::None, Line.Color, true, 7.f);
	}
	return LayerId + 2;
}

// ── 결과 화면 ──────────────────────────────────────────────────────────────

void USOResultWidget::NativeOnInitialized()
{
	BuildDefaultLayout();

	Super::NativeOnInitialized();

	SetIsFocusable(true);

	if (Btn_Retry)
	{
		Btn_Retry->OnClicked.AddDynamic(this, &USOResultWidget::HandleRetryClicked);
	}
	if (Btn_Leave)
	{
		Btn_Leave->OnClicked.AddDynamic(this, &USOResultWidget::HandleLeaveClicked);
	}
}

void USOResultWidget::ShowResult(bool bCleared, float Seconds, const TArray<FSOResultLine>& Lines)
{
	const FLinearColor TitleColor = bCleared ? SOUI::Accent : SOUI::Alert;
	if (Txt_Title)
	{
		Txt_Title->SetText(bCleared ? ClearTitle : FailTitle);
	}
	if (BannerBorder)
	{
		BannerBorder->SetBrush(SOUI::MakeBrush(TitleColor, SOUI::Ink, 2.f, 6.f));
	}
	else if (Txt_Title)
	{
		Txt_Title->SetColorAndOpacity(FSlateColor(TitleColor));
	}
	if (Txt_Subtitle)
	{
		Txt_Subtitle->SetText(bCleared ? ClearSubtitle : FailSubtitle);
	}
	if (Txt_Time)
	{
		Txt_Time->SetText(ResultTime(Seconds));
	}

	RebuildHeightBoxes(Lines);

	float MaxRise = 0.f;
	for (const FSOResultLine& Line : Lines)
	{
		for (const FVector2f& Point : Line.Points)
		{
			MaxRise = FMath::Max(MaxRise, Point.Y);
		}
	}
	if (Graph)
	{
		Graph->SetLines(Lines, Seconds, MaxRise);
	}
	if (Txt_GraphMax)
	{
		Txt_GraphMax->SetText(ResultMeters(MaxRise));
	}

	// 재도전은 실패했을 때만 (게임 모드가 실패 단계에서만 받아준다)
	if (UWidget* RetryTarget = RetryRow ? RetryRow.Get() : Btn_Retry.Get())
	{
		RetryTarget->SetVisibility(bCleared ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
	bShownCleared = bCleared;
}

void USOResultWidget::RebuildHeightBoxes(const TArray<FSOResultLine>& Lines)
{
	if (!Box_Heights || !WidgetTree)
	{
		return;
	}

	if (HeightValues.Num() != Lines.Num())
	{
		Box_Heights->ClearChildren();
		HeightNames.Reset();
		HeightValues.Reset();
		for (int32 Index = 0; Index < Lines.Num(); ++Index)
		{
			UBorder* Cell = ResultCell(WidgetTree, FMargin(10.f, 6.f));
			if (UHorizontalBoxSlot* CellSlot = Box_Heights->AddChildToHorizontalBox(Cell))
			{
				CellSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				CellSlot->SetPadding(FMargin(Index == 0 ? 0.f : 6.f, 0.f, 0.f, 0.f));
			}
			UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			Cell->SetContent(Column);

			UTextBlock* Name = ResultText(WidgetTree, FText::GetEmpty(), 12, SOUI::Ink, ETextJustify::Left);
			Name->SetClipping(EWidgetClipping::ClipToBounds);
			Column->AddChildToVerticalBox(Name);
			UTextBlock* Value = ResultText(WidgetTree, FText::GetEmpty(), 22, SOUI::Ink, ETextJustify::Left);
			Column->AddChildToVerticalBox(Value);

			HeightNames.Add(Name);
			HeightValues.Add(Value);
		}
	}

	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		HeightNames[Index]->SetText(Lines[Index].Name);
		HeightNames[Index]->SetColorAndOpacity(FSlateColor(Lines[Index].Color));
		HeightValues[Index]->SetText(ResultMeters(Lines[Index].MaxRise));
	}
}

void USOResultWidget::NotifyOpened()
{
	bRetryPending = false;
	if (Btn_Retry)
	{
		Btn_Retry->SetIsEnabled(true);
	}
	if (RetryLabel)
	{
		RetryLabel->SetText(RetryText);
	}

	// 열림 연출: 페이드 + 살짝 커지기
	if (PanelRoot && OpenFadeTime > 0.f)
	{
		OpenElapsed = 0.f;
		SetRenderOpacity(0.f);
		PanelRoot->SetRenderScale(FVector2D(OpenStartScale));
	}

	OnResultShown(bShownCleared);
}

void USOResultWidget::SetRetryPending()
{
	bRetryPending = true;
	if (Btn_Retry)
	{
		Btn_Retry->SetIsEnabled(false);
	}
	if (RetryLabel)
	{
		RetryLabel->SetText(RetryPendingText);
	}
}

void USOResultWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (OpenElapsed < 0.f || !PanelRoot)
	{
		return;
	}

	OpenElapsed = FMath::Min(OpenElapsed + InDeltaTime, OpenFadeTime);
	const float T = OpenFadeTime > 0.f ? OpenElapsed / OpenFadeTime : 1.f;
	const float Eased = 1.f - FMath::Square(1.f - T);
	SetRenderOpacity(Eased);
	PanelRoot->SetRenderScale(FVector2D(FMath::Lerp(OpenStartScale, 1.f, Eased)));
	if (T >= 1.f)
	{
		OpenElapsed = -1.f;
	}
}

void USOResultWidget::Retry()
{
	if (bRetryPending)
	{
		return;
	}
	if (ASOPlayerController* PC = GetOwningPlayer<ASOPlayerController>())
	{
		PC->RequestRetry();
	}
}

void USOResultWidget::LeaveSession()
{
	// 일시정지 메뉴의 나가기와 같은 경로 (호스트면 세션을 끝내고 메뉴 맵으로)
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UNetworkTestSessionSubsystem* Sessions = GameInstance->GetSubsystem<UNetworkTestSessionSubsystem>())
		{
			if (!Sessions->IsLeaving())
			{
				Sessions->LeaveSession();
			}
			return;
		}
	}

	if (APlayerController* PC = GetOwningPlayer())
	{
		PC->ConsoleCommand(TEXT("disconnect"));
	}
}

void USOResultWidget::HandleRetryClicked()
{
	Retry();
}

void USOResultWidget::HandleLeaveClicked()
{
	LeaveSession();
}

void USOResultWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (WidgetTree->RootWidget)
	{
		return; // WBP 에서 직접 만든 레이아웃이 있으면 그걸 쓴다
	}

	// 화면 전체: 잉크 45% 막. 게임 화면이 비쳐 보이고 클릭은 막는다
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Dim"));
	Dim->SetBrush(SOUI::MakeBrush(FLinearColor(SOUI::Ink.R, SOUI::Ink.G, SOUI::Ink.B, 0.45f), FLinearColor::Transparent, 0.f, 0.f));
	Dim->SetPadding(FMargin(0.f));
	Dim->SetHorizontalAlignment(HAlign_Center);
	Dim->SetVerticalAlignment(VAlign_Center);
	Dim->SetVisibility(ESlateVisibility::Visible);
	WidgetTree->RootWidget = Dim;

	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PanelSize"));
	PanelSize->SetWidthOverride(480.f);
	PanelSize->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	Dim->SetContent(PanelSize);
	PanelRoot = PanelSize;

	UVerticalBox* Outer = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Outer"));
	PanelSize->SetContent(Outer);

	// ── 보고서 카드 + 위에 걸친 배너 ──
	UOverlay* CardOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("CardOverlay"));
	Outer->AddChildToVerticalBox(CardOverlay);

	UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Card"));
	Card->SetBrush(SOUI::MakeBrush(SOUI::Paper, SOUI::Ink, 2.f, 10.f));
	Card->SetPadding(FMargin(0.f, 0.f, 20.f, 18.f));
	if (UOverlaySlot* CardSlot = CardOverlay->AddChildToOverlay(Card))
	{
		CardSlot->SetPadding(FMargin(0.f, 26.f, 0.f, 0.f)); // 배너가 카드 위로 반쯤 걸치게
		CardSlot->SetHorizontalAlignment(HAlign_Fill);
		CardSlot->SetVerticalAlignment(VAlign_Fill);
	}

	UHorizontalBox* CardRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("CardRow"));
	Card->SetContent(CardRow);

	// 왼쪽 스프링 노트 구멍
	UVerticalBox* Rings = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Rings"));
	if (UHorizontalBoxSlot* RingsSlot = CardRow->AddChildToHorizontalBox(Rings))
	{
		RingsSlot->SetPadding(FMargin(10.f, 44.f, 12.f, 8.f));
	}
	for (int32 Index = 0; Index < 11; ++Index)
	{
		USizeBox* Hole = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Hole->SetWidthOverride(10.f);
		Hole->SetHeightOverride(10.f);
		UBorder* Dot = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Dot->SetBrush(SOUI::MakeBrush(SOUI::Ink.CopyWithNewOpacity(0.75f), FLinearColor::Transparent, 0.f, 5.f));
		Hole->SetContent(Dot);
		if (UVerticalBoxSlot* HoleSlot = Rings->AddChildToVerticalBox(Hole))
		{
			HoleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
		}
	}

	UVerticalBox* Content = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Content"));
	if (UHorizontalBoxSlot* ContentSlot = CardRow->AddChildToHorizontalBox(Content))
	{
		ContentSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ContentSlot->SetPadding(FMargin(0.f, 40.f, 0.f, 0.f));
	}

	Txt_Subtitle = ResultText(WidgetTree, FailSubtitle, 13, SOUI::InkSoft);
	if (UVerticalBoxSlot* SubSlot = Content->AddChildToVerticalBox(Txt_Subtitle))
	{
		SubSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		SubSlot->SetHorizontalAlignment(HAlign_Center);
	}

	UTextBlock* ReportLabel = ResultText(WidgetTree, NSLOCTEXT("SOResult", "Report", "탈출 기록"), 11, SOUI::InkSoft, ETextJustify::Center);
	ReportLabel->SetFont(SOUI::MakeFont(11, 300));
	if (UVerticalBoxSlot* ReportSlot = Content->AddChildToVerticalBox(ReportLabel))
	{
		ReportSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
		ReportSlot->SetHorizontalAlignment(HAlign_Center);
	}

	// 플레이 시간 칸 + 플레이어별 오른 높이 칸
	UHorizontalBox* StatsRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("StatsRow"));
	if (UVerticalBoxSlot* StatsSlot = Content->AddChildToVerticalBox(StatsRow))
	{
		StatsSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}

	UBorder* TimeCell = ResultCell(WidgetTree, FMargin(12.f, 6.f));
	if (UHorizontalBoxSlot* TimeSlot = StatsRow->AddChildToHorizontalBox(TimeCell))
	{
		TimeSlot->SetPadding(FMargin(0.f, 0.f, 6.f, 0.f));
	}
	UVerticalBox* TimeColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	TimeCell->SetContent(TimeColumn);
	TimeColumn->AddChildToVerticalBox(ResultText(WidgetTree, NSLOCTEXT("SOResult", "TimeLabel", "플레이 시간"), 12, SOUI::InkSoft, ETextJustify::Left));
	Txt_Time = ResultText(WidgetTree, FText::GetEmpty(), 30, SOUI::Ink, ETextJustify::Left);
	TimeColumn->AddChildToVerticalBox(Txt_Time);

	Box_Heights = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Box_Heights"));
	if (UHorizontalBoxSlot* HeightsSlot = StatsRow->AddChildToHorizontalBox(Box_Heights))
	{
		HeightsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	// 오른 높이 그래프
	UHorizontalBox* GraphHeader = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* HeaderSlot = Content->AddChildToVerticalBox(GraphHeader))
	{
		HeaderSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	}
	if (UHorizontalBoxSlot* LabelSlot = GraphHeader->AddChildToHorizontalBox(
		ResultText(WidgetTree, NSLOCTEXT("SOResult", "GraphLabel", "오른 높이(m)"), 12, SOUI::InkSoft, ETextJustify::Left)))
	{
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	Txt_GraphMax = ResultText(WidgetTree, FText::GetEmpty(), 12, SOUI::InkSoft, ETextJustify::Right);
	GraphHeader->AddChildToHorizontalBox(Txt_GraphMax);

	UBorder* GraphCell = ResultCell(WidgetTree, FMargin(4.f));
	GraphCell->SetBrush(SOUI::MakeBrush(FLinearColor::White.CopyWithNewOpacity(0.55f), SOUI::InkSoft, 1.f, 6.f));
	Content->AddChildToVerticalBox(GraphCell);
	USizeBox* GraphSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	GraphSize->SetHeightOverride(130.f);
	GraphCell->SetContent(GraphSize);
	Graph = WidgetTree->ConstructWidget<USOHeightGraphWidget>(USOHeightGraphWidget::StaticClass(), TEXT("Graph"));
	GraphSize->SetContent(Graph);

	// 배너: 카드 위에 살짝 비스듬히 걸친 리본
	BannerBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Banner"));
	BannerBorder->SetBrush(SOUI::MakeBrush(SOUI::Alert, SOUI::Ink, 2.f, 6.f));
	BannerBorder->SetPadding(FMargin(36.f, 6.f, 36.f, 8.f));
	BannerBorder->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	BannerBorder->SetRenderTransformAngle(-3.f);
	if (UOverlaySlot* BannerSlot = CardOverlay->AddChildToOverlay(BannerBorder))
	{
		BannerSlot->SetHorizontalAlignment(HAlign_Center);
		BannerSlot->SetVerticalAlignment(VAlign_Top);
	}
	Txt_Title = ResultText(WidgetTree, FailTitle, 30, SOUI::Paper);
	Txt_Title->SetFont(SOUI::MakeFont(30, 80));
	BannerBorder->SetContent(Txt_Title);

	// ── 카드 아래 버튼 ──
	UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Buttons"));
	if (UVerticalBoxSlot* ButtonsSlot = Outer->AddChildToVerticalBox(Buttons))
	{
		ButtonsSlot->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	}

	UTextBlock* RetryButtonLabel = nullptr;
	UTextBlock* LeaveLabel = nullptr;
	Btn_Retry = MakeButton(Buttons, RetryText, true, RetryButtonLabel);
	RetryLabel = RetryButtonLabel;
	RetryRow = Btn_Retry ? Btn_Retry->GetParent() : nullptr;
	Btn_Leave = MakeButton(Buttons, LeaveText, false, LeaveLabel);
}

UButton* USOResultWidget::MakeButton(UHorizontalBox* Parent, const FText& Label, bool bPrimary, UTextBlock*& OutLabel)
{
	// 일시정지 메뉴 버튼과 같은 모양: 주 버튼은 잉크로 채움, 나머지는 종이에 테두리
	const FLinearColor Fill = bPrimary ? SOUI::Ink : SOUI::Paper;
	const FLinearColor PressedFill = bPrimary ? SOUI::InkPressed : SOUI::PaperPressed;
	const FLinearColor TextColor = bPrimary ? SOUI::Paper : SOUI::Ink;
	constexpr float Radius = 12.f;

	FButtonStyle Style;
	Style.SetNormal(SOUI::MakeBrush(Fill, SOUI::Ink, 2.f, Radius));
	Style.SetHovered(SOUI::MakeBrush(Fill, SOUI::Accent, 3.f, Radius));
	Style.SetPressed(SOUI::MakeBrush(PressedFill, SOUI::Accent, 3.f, Radius));
	SOUI::ApplyButtonSounds(Style);
	Style.SetDisabled(SOUI::MakeBrush(SOUI::PaperPressed, SOUI::InkSoft, 2.f, Radius));
	Style.SetNormalPadding(FMargin(0.f));
	Style.SetPressedPadding(FMargin(0.f));

	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	Button->SetStyle(Style);

	USizeBox* Height = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Height->SetHeightOverride(46.f);
	Height->SetContent(Button);
	if (UHorizontalBoxSlot* ButtonSlot = Parent->AddChildToHorizontalBox(Height))
	{
		ButtonSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ButtonSlot->SetPadding(FMargin(Parent->GetChildrenCount() > 1 ? 8.f : 0.f, 0.f, 0.f, 0.f));
	}

	OutLabel = ResultText(WidgetTree, Label, 17, TextColor);
	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->AddChild(OutLabel)))
	{
		ContentSlot->SetPadding(FMargin(0.f));
		ContentSlot->SetHorizontalAlignment(HAlign_Center);
		ContentSlot->SetVerticalAlignment(VAlign_Center);
	}
	return Button;
}
