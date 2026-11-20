// SOMatchGuideWidget.cpp

#include "UI/SOMatchGuideWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CapsuleComponent.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Data/SOLevelBalanceRow.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Environment/SOWaterRise.h"
#include "FX/SOGameSoundSubsystem.h"
#include "GameFramework/PlayerState.h"
#include "GameMode/SOGameState.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "Player/Controller/SOPlayerController.h"
#include "SOMaterial/SOMaterial.h"
#include "SOMaterial/SOMaterialInteractionComponent.h"
#include "UI/SOHUDWidget.h"
#include "UI/SOUIStyle.h"

namespace SOGuideUI
{
	const FLinearColor Water(FColor(0x3E, 0x8E, 0xC4));

	UTextBlock* GuideText(UWidgetTree* Tree, const FText& Text, int32 Size, const FLinearColor& Color)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Block->SetText(Text);
		Block->SetFont(SOUI::MakeFont(Size));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetShadowColorAndOpacity(FLinearColor::Transparent);
		return Block;
	}

	// 잉크색 작은 키 칩: [E] [휠 · 우클릭] ...
	UBorder* KeyChip(UWidgetTree* Tree, const FText& Key)
	{
		UBorder* Chip = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Chip->SetBrush(SOUI::MakeBrush(SOUI::Ink, SOUI::Ink, 0.f, 5.f));
		Chip->SetPadding(FMargin(6.f, 1.f, 6.f, 1.f));
		Chip->SetContent(GuideText(Tree, Key, 11, SOUI::Paper));
		return Chip;
	}

	FSlateBrush DotBrush(bool bDone)
	{
		return SOUI::MakeBrush(bDone ? SOUI::Accent : FLinearColor::Transparent, SOUI::Ink, 1.5f, 7.f);
	}

	// 경기를 시작하는 인원 (시네마틱 시작 조건과 같은 표)
	int32 GetRequiredPlayers()
	{
		static TWeakObjectPtr<UDataTable> Cached;
		if (!Cached.IsValid())
		{
			Cached = LoadObject<UDataTable>(nullptr, TEXT("/Game/Stick_On/Data/DT_LevelBalance.DT_LevelBalance"));
		}
		const FSOLevelBalanceRow* Row = Cached.IsValid() ? Cached->FindRow<FSOLevelBalanceRow>(TEXT("Default"), TEXT("SOGuide")) : nullptr;
		return Row ? FMath::Max(1, Row->RequiredPlayerCount) : 2;
	}

	// 플레이어 이름 목록 (참가·이탈 알림용)
	TArray<FString> CollectPlayerNames(const AGameStateBase* State)
	{
		TArray<FString> Names;
		for (const APlayerState* Member : State->PlayerArray)
		{
			if (Member && !Member->IsOnlyASpectator())
			{
				Names.Add(Member->GetPlayerName());
			}
		}
		return Names;
	}
}

void USOMatchGuideWidget::NativeOnInitialized()
{
	BuildLayout();
	StepDone.Init(false, static_cast<int32>(EStep::Count));
	Super::NativeOnInitialized();
}

void USOMatchGuideWidget::BuildLayout()
{
	using namespace SOGuideUI;

	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (WidgetTree->RootWidget)
	{
		return;
	}

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
	Root->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = Root;

	// ── 왼쪽 가운데: 판자 붙이기 튜토리얼 ──
	TutorialCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TutorialCard"));
	TutorialCard->SetBrush(SOUI::MakeBrush(SOUI::Paper.CopyWithNewOpacity(0.94f), SOUI::Ink, 2.f, 12.f));
	TutorialCard->SetPadding(FMargin(14.f, 10.f, 14.f, 12.f));
	TutorialCard->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* CardSlot = Root->AddChildToOverlay(TutorialCard))
	{
		CardSlot->SetHorizontalAlignment(HAlign_Left);
		CardSlot->SetVerticalAlignment(VAlign_Center);
		CardSlot->SetPadding(FMargin(28.f, 0.f, 0.f, 0.f));
	}

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	TutorialCard->SetContent(Column);

	UBorder* TitleTag = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	TitleTag->SetBrush(SOUI::MakeBrush(SOUI::Accent, SOUI::Ink, 1.5f, 6.f));
	TitleTag->SetPadding(FMargin(8.f, 2.f, 8.f, 2.f));
	TitleTag->SetContent(GuideText(WidgetTree, NSLOCTEXT("SOGuide", "Title", "판자 붙이기"), 13, SOUI::Paper));
	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(TitleTag))
	{
		TitleSlot->SetHorizontalAlignment(HAlign_Left);
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	}

	const TPair<FText, FText> Steps[] = {
		{ NSLOCTEXT("SOGuide", "KeyCarry", "E"), NSLOCTEXT("SOGuide", "StepCarry", "판자 앞에서 들기") },
		{ NSLOCTEXT("SOGuide", "KeyAdjust", "휠 · 우클릭"), NSLOCTEXT("SOGuide", "StepAdjust", "거리 조절 · 기울이기") },
		{ NSLOCTEXT("SOGuide", "KeySupport", "빈손 좌클릭 꾹"), NSLOCTEXT("SOGuide", "StepSupport", "팀원이 든 판자 받쳐 주기") },
		{ NSLOCTEXT("SOGuide", "KeyJoin", "2 / 3 → 좌클릭"), NSLOCTEXT("SOGuide", "StepJoin", "본드건·네일건으로 붙이기") },
	};
	for (const TPair<FText, FText>& Step : Steps)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UVerticalBoxSlot* RowSlot = Column->AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(FMargin(0.f, 3.f, 0.f, 3.f));
		}

		// 동그라미: 해내면 주황으로 채워진다
		USizeBox* DotSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		DotSize->SetWidthOverride(14.f);
		DotSize->SetHeightOverride(14.f);
		UBorder* Dot = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Dot->SetBrush(DotBrush(false));
		DotSize->SetContent(Dot);
		StepDots.Add(Dot);
		if (UHorizontalBoxSlot* DotSlot = Row->AddChildToHorizontalBox(DotSize))
		{
			DotSlot->SetVerticalAlignment(VAlign_Center);
			DotSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		}

		if (UHorizontalBoxSlot* ChipSlot = Row->AddChildToHorizontalBox(KeyChip(WidgetTree, Step.Key)))
		{
			ChipSlot->SetVerticalAlignment(VAlign_Center);
			ChipSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		}

		UTextBlock* Label = GuideText(WidgetTree, Step.Value, 14, SOUI::Ink);
		StepTexts.Add(Label);
		if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(Label))
		{
			LabelSlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	TutorialFooter = GuideText(WidgetTree, FText::GetEmpty(), 12, SOUI::InkSoft);
	TutorialFooter->SetAutoWrapText(true);
	TutorialFooter->SetVisibility(ESlateVisibility::Collapsed); // 다 익혔을 때만 보인다
	if (UVerticalBoxSlot* FooterSlot = Column->AddChildToVerticalBox(TutorialFooter))
	{
		FooterSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}

	// ── 오른쪽 가운데: 수위계 ──
	WaterCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("WaterCard"));
	WaterCard->SetBrush(SOUI::MakeBrush(SOUI::Paper.CopyWithNewOpacity(0.94f), SOUI::Ink, 2.f, 12.f));
	WaterCard->SetPadding(FMargin(10.f, 8.f, 10.f, 8.f));
	WaterCard->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* WaterSlot = Root->AddChildToOverlay(WaterCard))
	{
		WaterSlot->SetHorizontalAlignment(HAlign_Right);
		WaterSlot->SetVerticalAlignment(VAlign_Center);
		WaterSlot->SetPadding(FMargin(0.f, 0.f, 28.f, 0.f));
	}

	UVerticalBox* WaterColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	WaterCard->SetContent(WaterColumn);

	UTextBlock* WaterLabel = GuideText(WidgetTree, NSLOCTEXT("SOGuide", "WaterLabel", "수위"), 13, SOUI::Ink);
	if (UVerticalBoxSlot* LabelSlot = WaterColumn->AddChildToVerticalBox(WaterLabel))
	{
		LabelSlot->SetHorizontalAlignment(HAlign_Center);
	}

	USizeBox* BarSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	BarSize->SetWidthOverride(18.f);
	BarSize->SetHeightOverride(180.f);
	WaterBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("WaterBar"));
	WaterBar->SetBarFillType(EProgressBarFillType::BottomToTop);
	FProgressBarStyle BarStyle;
	BarStyle.BackgroundImage = SOUI::MakeBrush(SOUI::PaperPressed, SOUI::Ink, 1.5f, 6.f);
	BarStyle.FillImage = SOUI::MakeBrush(FLinearColor::White, FLinearColor::Transparent, 0.f, 5.f);
	BarStyle.MarqueeImage = BarStyle.FillImage;
	WaterBar->SetWidgetStyle(BarStyle);
	WaterBar->SetFillColorAndOpacity(Water);
	WaterBar->SetPercent(0.f);
	BarSize->SetContent(WaterBar);
	if (UVerticalBoxSlot* BarSlot = WaterColumn->AddChildToVerticalBox(BarSize))
	{
		BarSlot->SetHorizontalAlignment(HAlign_Center);
		BarSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 6.f));
	}

	WaterDistanceText = GuideText(WidgetTree, FText::GetEmpty(), 13, SOUI::Ink);
	WaterDistanceText->SetJustification(ETextJustify::Center);
	if (UVerticalBoxSlot* DistSlot = WaterColumn->AddChildToVerticalBox(WaterDistanceText))
	{
		DistSlot->SetHorizontalAlignment(HAlign_Center);
	}
	WaterRateText = GuideText(WidgetTree, FText::GetEmpty(), 11, SOUI::InkSoft);
	WaterRateText->SetJustification(ETextJustify::Center);
	WaterRateText->SetVisibility(ESlateVisibility::Collapsed); // 오르는 속도 줄은 숨긴다 (속도가 빨라지면 위 알림으로만)
	if (UVerticalBoxSlot* RateSlot = WaterColumn->AddChildToVerticalBox(WaterRateText))
	{
		RateSlot->SetHorizontalAlignment(HAlign_Center);
	}

	// ── 위 가운데: 대기·알림 알약 ──
	BannerPill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BannerPill"));
	BannerPill->SetBrush(SOUI::MakeBrush(SOUI::Paper, SOUI::Ink, 2.f, 14.f));
	BannerPill->SetPadding(FMargin(16.f, 6.f, 16.f, 6.f));
	BannerPill->SetVisibility(ESlateVisibility::Collapsed);
	if (UOverlaySlot* BannerSlot = Root->AddChildToOverlay(BannerPill))
	{
		BannerSlot->SetHorizontalAlignment(HAlign_Center);
		BannerSlot->SetVerticalAlignment(VAlign_Top);
		BannerSlot->SetPadding(FMargin(0.f, 96.f, 0.f, 0.f));
	}
	BannerText = GuideText(WidgetTree, FText::GetEmpty(), 16, SOUI::Ink);
	BannerPill->SetContent(BannerText);
}

void USOMatchGuideWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// HUD 가 숨으면(시네마틱·관전·결과) 같이 숨는다
	const ASOPlayerController* PC = Cast<ASOPlayerController>(GetOwningPlayer());
	const USOHUDWidget* HUD = PC ? PC->GetHUDWidget() : nullptr;
	const bool bHUDShown = HUD && HUD->GetVisibility() != ESlateVisibility::Collapsed && HUD->GetVisibility() != ESlateVisibility::Hidden;
	if (UWidget* Root = WidgetTree ? WidgetTree->RootWidget.Get() : nullptr)
	{
		Root->SetVisibility(bHUDShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (!bHUDShown)
	{
		return;
	}

	UpdateTutorial(InDeltaTime);
	UpdateWaterGauge(InDeltaTime);
	UpdateBanner(InDeltaTime);
}

void USOMatchGuideWidget::CompleteStep(EStep Step)
{
	const int32 Index = static_cast<int32>(Step);
	if (!StepDone.IsValidIndex(Index) || StepDone[Index])
	{
		return;
	}
	StepDone[Index] = true;
	if (USOGameSoundSubsystem* Sound = GetWorld() ? GetWorld()->GetSubsystem<USOGameSoundSubsystem>() : nullptr)
	{
		Sound->PlayUISound(StepDone.Contains(false) ? TEXT("SW_SOTutorialStep") : TEXT("SW_SOTutorialDone"), 0.7f);
	}
	if (StepDots.IsValidIndex(Index))
	{
		StepDots[Index]->SetBrush(SOGuideUI::DotBrush(true));
	}
	if (StepTexts.IsValidIndex(Index))
	{
		StepTexts[Index]->SetColorAndOpacity(FSlateColor(SOUI::InkSoft));
	}
}

bool USOMatchGuideWidget::DetectNewJoint()
{
	// 본드·네일로 붙인 판자 = 내 주변에서 새로 Joined 가 된 판자
	const APawn* Pawn = GetOwningPlayerPawn();
	UWorld* World = GetWorld();
	if (!Pawn || !World)
	{
		return false;
	}

	constexpr float ScanRadiusSq = 900.f * 900.f;
	bool bFoundNew = false;
	for (TActorIterator<ASOMaterial> It(World); It; ++It)
	{
		ASOMaterial* Material = *It;
		if (Material->GetState() != EMaterialState::Joined
			|| FVector::DistSquared(Material->GetActorLocation(), Pawn->GetActorLocation()) > ScanRadiusSq)
		{
			continue;
		}
		bool bAlreadyKnown = false;
		KnownJoined.Add(Material, &bAlreadyKnown);
		bFoundNew |= bJointBaselineTaken && !bAlreadyKnown;
	}
	bJointBaselineTaken = true;
	return bFoundNew;
}

void USOMatchGuideWidget::UpdateTutorial(float DeltaTime)
{
	const ASOGameState* State = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	const bool bInProgress = State && State->GetMatchPhase() == ESOMatchPhase::InProgress;
	if (bTutorialFinished || !bInProgress)
	{
		TutorialCard->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	TutorialCard->SetVisibility(ESlateVisibility::HitTestInvisible);

	// 다 익힌 뒤: 잠깐 칭찬을 띄우고 왼쪽으로 빠지며 사라진다
	if (TutorialOutroTime >= 0.f)
	{
		TutorialOutroTime += DeltaTime;
		constexpr float Hold = 2.5f;
		constexpr float Fade = 0.6f;
		const float T = FMath::Clamp((TutorialOutroTime - Hold) / Fade, 0.f, 1.f);
		TutorialCard->SetRenderOpacity(1.f - T);
		TutorialCard->SetRenderTranslation(FVector2D(-40.f * T * T, 0.f));
		if (T >= 1.f)
		{
			bTutorialFinished = true;
		}
		return;
	}

	const ASOPlayerCharacter* Character = Cast<ASOPlayerCharacter>(GetOwningPlayerPawn());
	const USOMaterialInteractionComponent* Interaction = Character ? Character->FindComponentByClass<USOMaterialInteractionComponent>() : nullptr;
	if (!Character || !Interaction)
	{
		return;
	}

	const bool bCarrying = Interaction->GetCarriedMaterial() != nullptr;
	if (bCarrying)
	{
		CompleteStep(EStep::Carry);
		if (Character->IsCarryRotateHeld())
		{
			CompleteStep(EStep::Adjust);
		}
	}
	if (Interaction->IsSupporting())
	{
		CompleteStep(EStep::Support);
	}

	// 접합 확인은 무거우니 0.25초마다. 손에 공구를 들었을 때만 새 접합을 본다
	JointScanTimer -= DeltaTime;
	if (JointScanTimer <= 0.f)
	{
		JointScanTimer = 0.25f;
		const ESOHandSlot Hand = Character->GetHandSlot();
		const bool bHasTool = Hand == ESOHandSlot::BondGun || Hand == ESOHandSlot::NailGun;
		if (DetectNewJoint() && bHasTool)
		{
			CompleteStep(EStep::Join);
		}
	}

	if (!StepDone.Contains(false))
	{
		TutorialOutroTime = 0.f;
		TutorialFooter->SetText(NSLOCTEXT("SOGuide", "Done", "다 익혔어요! 이제 옥상까지 길을 만들어요."));
		TutorialFooter->SetColorAndOpacity(FSlateColor(SOUI::Accent));
		TutorialFooter->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

void USOMatchGuideWidget::UpdateWaterGauge(float DeltaTime)
{
	UWorld* World = GetWorld();
	const ASOGameState* State = World ? World->GetGameState<ASOGameState>() : nullptr;
	const ACharacter* Character = Cast<ACharacter>(GetOwningPlayerPawn());
	const bool bInProgress = State && State->GetMatchPhase() == ESOMatchPhase::InProgress;

	if (!WaterRise.IsValid() && World && World->GetTimeSeconds() >= NextWaterSearchTime)
	{
		NextWaterSearchTime = World->GetTimeSeconds() + 2.f;
		TActorIterator<ASOWaterRise> It(World);
		WaterRise = It ? *It : nullptr;
	}
	if (!bInProgress || !Character || !WaterRise.IsValid())
	{
		WaterCard->SetVisibility(ESlateVisibility::Collapsed);
		LastRiseRate = -1.f;
		return;
	}
	WaterCard->SetVisibility(ESlateVisibility::HitTestInvisible);

	const float Time = State->GetMatchTime();
	const float WaterZ = WaterRise->GetWaterZAtTime(Time);
	const float FeetZ = Character->GetActorLocation().Z - Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Distance = FeetZ - WaterZ;

	// 막대: 물이 GaugeRange 안으로 들어오면 아래에서부터 차오른다
	const float TargetFill = FMath::Clamp(1.f - Distance / WaterGaugeRange, 0.f, 1.f);
	DisplayedWaterFill = FMath::FInterpTo(DisplayedWaterFill, TargetFill, DeltaTime, 4.f);
	WaterBar->SetPercent(DisplayedWaterFill);

	const bool bDanger = Distance < WaterDangerDistance;
	// 위험하면 막대가 깜빡인다
	const float Pulse = bDanger ? 0.65f + 0.35f * FMath::Abs(FMath::Sin(World->GetTimeSeconds() * 5.f)) : 1.f;
	WaterBar->SetFillColorAndOpacity((bDanger ? SOUI::Alert : SOGuideUI::Water).CopyWithNewOpacity(Pulse));

	FNumberFormattingOptions OneDecimal;
	OneDecimal.MinimumFractionalDigits = 1;
	OneDecimal.MaximumFractionalDigits = 1;
	WaterDistanceText->SetText(Distance > 0.f
		? FText::Format(NSLOCTEXT("SOGuide", "WaterBelow", "-{0}m"), FText::AsNumber(Distance / 100.f, &OneDecimal))
		: FText::Format(NSLOCTEXT("SOGuide", "WaterAbove", "+{0}m"), FText::AsNumber(-Distance / 100.f, &OneDecimal)));
	WaterDistanceText->SetColorAndOpacity(FSlateColor(bDanger ? SOUI::Alert : SOUI::Ink));

	// 1분에 오르는 높이 (지금부터 30초 동안의 평균)
	const float RiseRate = (WaterRise->GetWaterZAtTime(Time + 30.f) - WaterZ) * 2.f;
	WaterRateText->SetText(FText::Format(NSLOCTEXT("SOGuide", "WaterRate", "1분에\n+{0}m"), FText::AsNumber(RiseRate / 100.f, &OneDecimal)));

	if (LastRiseRate >= 0.f && RiseRate > LastRiseRate + 1.f)
	{
		ShowNotice(NSLOCTEXT("SOGuide", "Faster", "물이 더 빨리 차올라요!"), true);
	}
	LastRiseRate = RiseRate;
}

void USOMatchGuideWidget::ShowNotice(const FText& Text, bool bAlert)
{
	if (USOGameSoundSubsystem* Sound = GetWorld() ? GetWorld()->GetSubsystem<USOGameSoundSubsystem>() : nullptr)
	{
		Sound->PlayUISound(TEXT("SW_SONotice"), 0.7f);
	}
	NoticeMessage = Text;
	bNoticeAlert = bAlert;
	NoticeRemaining = NoticeTime;
}

void USOMatchGuideWidget::UpdateBanner(float DeltaTime)
{
	UWorld* World = GetWorld();
	const ASOGameState* State = World ? World->GetGameState<ASOGameState>() : nullptr;
	if (!State)
	{
		BannerPill->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	// 경기 중 팀원이 나가면 알린다
	const TArray<FString> Names = SOGuideUI::CollectPlayerNames(State);
	if (bPlayersTracked && State->GetMatchPhase() == ESOMatchPhase::InProgress)
	{
		for (const FString& Previous : LastPlayerNames)
		{
			if (!Names.Contains(Previous))
			{
				ShowNotice(FText::Format(NSLOCTEXT("SOGuide", "Left", "{0} 님이 나갔어요"), FText::FromString(Previous)), true);
			}
		}
	}
	LastPlayerNames = Names;
	bPlayersTracked = true;

	FText Text;
	bool bAlert = false;
	if (NoticeRemaining > 0.f)
	{
		NoticeRemaining -= DeltaTime;
		Text = NoticeMessage;
		bAlert = bNoticeAlert;
	}
	else if (State->GetMatchPhase() == ESOMatchPhase::WaitingToStart)
	{
		const int32 Required = SOGuideUI::GetRequiredPlayers();
		if (Names.Num() < Required)
		{
			Text = FText::Format(NSLOCTEXT("SOGuide", "Waiting", "팀원을 기다리는 중  {0} / {1}"), Names.Num(), Required);
		}
	}

	if (Text.IsEmpty())
	{
		BannerPill->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	BannerPill->SetVisibility(ESlateVisibility::HitTestInvisible);
	BannerPill->SetBrush(SOUI::MakeBrush(bAlert ? SOUI::Alert : SOUI::Paper, SOUI::Ink, 2.f, 14.f));
	BannerText->SetColorAndOpacity(FSlateColor(bAlert ? SOUI::Paper : SOUI::Ink));
	BannerText->SetText(Text);
}
