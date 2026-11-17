// Fill out your copyright notice in the Description page of Project Settings.
#include "SOHUDWidget.h"
#include "EngineUtils.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Pawn.h"
#include "../Environment/SOWaveDirector.h"
#include "../Environment/SOWindDirector.h"
#include "../Player/State/SOPlayerState.h"
#include "../SOInventory/SOBackpack.h"
#include "../SOInventory/SOInventoryComponent.h"
#include "../Player/Component/SOBondGunComponent.h"
#include "../Player/Component/SONailGunComponent.h"
#include "../SOInventory/SOInventoryTypes.h"
#include "../SOMaterial/SOMaterial.h"
#include "../Player/Character/SOPlayerCharacter.h"
#include "../Player/Controller/SOPlayerController.h"
#include "SOItemSlotWidget.h"
#include "SOBackpackPanelWidget.h"
#include "GameFramework/PlayerState.h"
#include "Components/PanelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Border.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

namespace
{
	constexpr float DirectorSearchInterval = 1.f;
	constexpr float StaminaEpsilon = 0.05f;
	constexpr float JoinProgressEpsilon = 0.01f;

	// 공통 팔레트 (종이 / 잉크 / 경고)
	const FLinearColor HudPaper(FColor(0xF3, 0xE9, 0xD2));
	const FLinearColor HudInk(FColor(0x3B, 0x2A, 0x1E));
	const FLinearColor HudAlert(FColor(0xC9, 0x45, 0x2F));
	const FLinearColor HudAccent(FColor(0xE0, 0x78, 0x2F));

	FSlateBrush MakeHudBrush(const FLinearColor& Fill, const FLinearColor& Outline, float Width, const FVector4& Radii)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radii, FSlateColor(Outline), Width);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return Brush;
	}

	FSlateFontInfo MakeHudFont(int32 Size)
	{
		FSlateFontInfo Font;
		Font.FontObject = LoadObject<UObject>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
		Font.TypefaceFontName = TEXT("Bold");
		Font.Size = Size;
		return Font;
	}

	// 생성자에서만 부른다. /Game/Stick_On/UI/Icons/<Name>
	UTexture2D* FindHudIcon(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/Stick_On/UI/Icons/%s.%s"), Name, Name);
		ConstructorHelpers::FObjectFinder<UTexture2D> Finder(*Path);
		return Finder.Succeeded() ? Finder.Object : nullptr;
	}

	// WBP_SOHUD 안의 슬롯 위젯 이름 (기본 슬롯 2칸, 배낭 슬롯 4칸)
	const FName BaseSlotWidgetNames[] = { TEXT("BaseSlot_0"), TEXT("BaseSlot_1") };
	const FName BackpackSlotWidgetNames[] = { TEXT("BaseSlot_3"), TEXT("BaseSlot_4"), TEXT("BaseSlot_5"), TEXT("BaseSlot_6") };

	// HUD 안에서 슬롯 위젯(WBP_SOItemSlot)을 이름으로 찾는다. 범위 밖이거나 없으면 nullptr
	UUserWidget* FindSlotWidget(const UUserWidget* Hud, bool bBackpack, int32 Index)
	{
		const FName* Names = bBackpack ? BackpackSlotWidgetNames : BaseSlotWidgetNames;
		const int32 Count = bBackpack ? UE_ARRAY_COUNT(BackpackSlotWidgetNames) : UE_ARRAY_COUNT(BaseSlotWidgetNames);
		if (!Hud || Index < 0 || Index >= Count)
		{
			return nullptr;
		}
		return Cast<UUserWidget>(Hud->GetWidgetFromName(Names[Index]));
	}

	// 슬롯을 감싸는 위젯(HB_Backpack, 캔버스, HUD 루트 등)이 "Not Hit-Testable (Self & All Children)"이면
	// 안쪽 슬롯까지 클릭이 내려가지 않아 드래그가 안 된다. 그런 부모는 "Self만 무시"로 바꿔 자식은 클릭되게 한다
	void AllowClicksToReachSlot(UWidget* SlotWidget, UUserWidget* Hud)
	{
		for (UWidget* Parent = SlotWidget ? SlotWidget->GetParent() : nullptr; Parent; Parent = Parent->GetParent())
		{
			if (Parent->GetVisibility() == ESlateVisibility::HitTestInvisible)
			{
				Parent->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			}
		}

		if (Hud && Hud->GetVisibility() == ESlateVisibility::HitTestInvisible)
		{
			Hud->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
	}

	// 슬롯 위젯(WBP_SOItemSlot) 안의 이름·남은 양 위젯을 C++에서 직접 채운다.
	// BP에서 SetSlotInfo를 연결하지 않아도 동작하게 하기 위함. 위젯이 없으면 아무것도 하지 않는다.
	void ApplySlotInfoToWidget(UUserWidget* SlotWidget, const FText& DisplayName, float RemainingFraction)
	{
		if (!SlotWidget)
		{
			return;
		}

		// 아이템 이름은 쓰지 않는다 (아이콘만 보고 알아보게)
		if (UWidget* NameText = SlotWidget->GetWidgetFromName(TEXT("TXT_Name")))
		{
			NameText->SetVisibility(ESlateVisibility::Collapsed);
		}

		if (UProgressBar* RemainingBar = Cast<UProgressBar>(SlotWidget->GetWidgetFromName(TEXT("PB_Remaining"))))
		{
			if (RemainingFraction >= 0.f)
			{
				RemainingBar->SetPercent(RemainingFraction);
				RemainingBar->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
			else
			{
				RemainingBar->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}
}

USOHUDWidget::USOHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 진행 링 머티리얼을 기본값으로 걸어 둔다 (경로로 늦게 불러오면 패키징 때 빠질 수 있어서 하드 참조)
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> RingMaterial(
		TEXT("/Game/Stick_On/UI/M_SOProgressRing.M_SOProgressRing"));
	if (RingMaterial.Succeeded())
	{
		ProgressRingMaterial = RingMaterial.Object;
	}

	// 아이콘 없는 아이템용 대체 아이콘 (점선 상자 + 물음표). 하드 참조라 패키징에도 포함된다
	static ConstructorHelpers::FObjectFinder<UTexture2D> UnknownIcon(
		TEXT("/Game/Stick_On/UI/Icons/T_Icon_ItemUnknown.T_Icon_ItemUnknown"));
	if (UnknownIcon.Succeeded())
	{
		FallbackItemIcon = UnknownIcon.Object;
	}

	// 안내 칩 아이콘 (글자 대신)
	Icons.MouseLMB = FindHudIcon(TEXT("T_Icon_Mouse_LMB"));
	Icons.BondAim = FindHudIcon(TEXT("T_Icon_BondAim"));
	Icons.NailShoot = FindHudIcon(TEXT("T_Icon_NailShoot"));
	Icons.ArrowRight = FindHudIcon(TEXT("T_Icon_ArrowRight"));
	Icons.BondGun = FindHudIcon(TEXT("T_Icon_BondGun"));
	Icons.NailGun = FindHudIcon(TEXT("T_Icon_NailGun"));
	Icons.Dismantle = FindHudIcon(TEXT("T_Icon_Dismantle"));
	Icons.Break = FindHudIcon(TEXT("T_Icon_Break"));
	Icons.Collapse = FindHudIcon(TEXT("T_Icon_Collapse"));
	Icons.TooFar = FindHudIcon(TEXT("T_Icon_TooFar"));
	Icons.Rider = FindHudIcon(TEXT("T_Icon_Rider"));
	Icons.Lock = FindHudIcon(TEXT("T_Icon_Lock"));
	Icons.Check = FindHudIcon(TEXT("T_Icon_Check"));
	Icons.Cross = FindHudIcon(TEXT("T_Icon_Cross"));
	Icons.Wave = FindHudIcon(TEXT("T_Icon_Wave"));
	Icons.Wind = FindHudIcon(TEXT("T_Icon_Wind"));
	Icons.MarkCheck = FindHudIcon(TEXT("T_Icon_MarkCheck"));
	Icons.MarkCross = FindHudIcon(TEXT("T_Icon_MarkCross"));
	Icons.BondItem = FindHudIcon(TEXT("T_Icon_Bond"));
	Icons.NailItem = FindHudIcon(TEXT("T_Icon_Nail"));
}

void USOHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ResetCachedState();


	ActiveHint = EControlHint::None;
	for (EControlHint Hint : { EControlHint::Carry, EControlHint::Rotate, EControlHint::Support })
	{
		if (UWidget* Group = GetHintGroup(Hint))
		{
			Group->SetVisibility(ESlateVisibility::Collapsed);
			// 튀어나오는 효과의 기준점: 오른쪽 아래에 붙은 판자 힌트는 오른쪽 아래, 조준점 아래 힌트는 위쪽 가운데
			Group->SetRenderTransformPivot(Hint == EControlHint::Carry ? FVector2D(1.f, 1.f) : FVector2D(0.5f, 0.f));
			Group->SetRenderScale(FVector2D(1.f));
		}
	}
}

void USOHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// 손그림 조작 힌트 그룹 (없으면 nullptr → 예전 안내 문구 사용).
	// 위젯이 화면에 그려지기 전(여기)에 한 번만 ScaleBox로 감싸고 아이콘 크기를 맞춘다
	CarryHints = GetWidgetFromName(TEXT("HB_CarryHints"));
	RotateHints = GetWidgetFromName(TEXT("HB_RotateHints"));
	SupportHints = GetWidgetFromName(TEXT("HB_SupportHints"));
	for (EControlHint Hint : { EControlHint::Carry, EControlHint::Rotate, EControlHint::Support })
	{
		if (UWidget* Group = GetHintGroup(Hint))
		{
			NormalizeHintIcons(Group);
			WrapInScaleBox(Group, HintScale);
		}
	}

	SetupHandBar();
	CreatePromptChip();
	CreateProgressRing();
	CreateAmmoPanel();

	// 흐려질 때 테두리도 같이 흐리도록 테두리 있는 위젯을 모아 둔다
	CollectOutlines(QuickbarRoot.Get(), QuickbarOutlines);
	CollectOutlines(AmmoPanel, AmmoOutlines);

	// 아이콘 칩을 쓰면 예전 글자 위젯은 숨긴다 (안내 알약, 실패 토스트, 파도·돌풍 글자 배지, 지지 안내 큰 글씨)
	if (PromptChip)
	{
		for (const TCHAR* Name : { TEXT("BD_Prompt"), TEXT("TXT_Prompt"), TEXT("BD_Toast"), TEXT("TXT_Toast"),
			TEXT("BDG_Wave"), TEXT("TXT_Wave"), TEXT("BDG_Gust"), TEXT("TXT_Gust"), TEXT("VB_SupportHints") })
		{
			if (UWidget* Legacy = GetWidgetFromName(Name))
			{
				Legacy->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}
	if (ProgressRingRoot)
	{
		if (UWidget* LegacyBar = GetWidgetFromName(TEXT("PB_Join")))
		{
			LegacyBar->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// 스태미나 바 (자동 숨김 대상)
	for (const TCHAR* Name : { TEXT("PB_Stamina"), TEXT("PB_StaminaMax") })
	{
		if (UWidget* Bar = GetWidgetFromName(Name))
		{
			StaminaWidgets.Add(Bar);
		}
	}
	for (const TWeakObjectPtr<UWidget>& Bar : StaminaWidgets)
	{
		CollectOutlines(Bar.Get(), StaminaOutlines); // 스태미나 바를 찾은 뒤에 모아야 한다
	}
}

void USOHUDWidget::SetupHandBar()
{
	UWidget* Hand1 = GetWidgetFromName(TEXT("HandSlot_1"));
	UWidget* Base0 = GetWidgetFromName(TEXT("BaseSlot_0"));
	UWidget* Base1 = GetWidgetFromName(TEXT("BaseSlot_1"));

	// 같은 HorizontalBox 안에서 BaseSlot(4·5번)이 HandSlot(1~3번)보다 앞에 있으면 맨 뒤로 보낸다
	UHorizontalBox* Bar = Hand1 ? Cast<UHorizontalBox>(Hand1->GetParent()) : nullptr;
	if (Bar && Base0 && Base0->GetParent() == Bar && Bar->GetChildIndex(Base0) < Bar->GetChildIndex(Hand1))
	{
		for (UWidget* Base : { Base0, Base1 })
		{
			UHorizontalBoxSlot* OldSlot = Base ? Cast<UHorizontalBoxSlot>(Base->Slot) : nullptr;
			if (!OldSlot)
			{
				continue;
			}
			const FMargin SlotPadding = OldSlot->GetPadding();
			const FSlateChildSize Size = OldSlot->GetSize();
			const EHorizontalAlignment HAlign = OldSlot->GetHorizontalAlignment();
			const EVerticalAlignment VAlign = OldSlot->GetVerticalAlignment();

			Bar->RemoveChild(Base);
			if (UHorizontalBoxSlot* NewSlot = Bar->AddChildToHorizontalBox(Base))
			{
				NewSlot->SetPadding(SlotPadding);
				NewSlot->SetSize(Size);
				NewSlot->SetHorizontalAlignment(HAlign);
				NewSlot->SetVerticalAlignment(VAlign);
			}
		}
	}

	HandBarSlots.Reset();
	for (const TCHAR* Name : { TEXT("HandSlot_1"), TEXT("HandSlot_2"), TEXT("HandSlot_3"), TEXT("BaseSlot_0"), TEXT("BaseSlot_1") })
	{
		UWidget* BarSlot = GetWidgetFromName(Name);
		HandBarSlots.Add(BarSlot);
		if (BarSlot)
		{
			// 기울기·띄우기는 칸 아래 가운데를 기준으로. 처음엔 모두 흐리게(고른 칸은 Tick에서 밝아짐)
			BarSlot->SetRenderTransformPivot(FVector2D(0.5f, 1.f));
			BarSlot->SetRenderOpacity(HandSlotDimOpacity);
		}
	}
	HandSlotBlend.Init(0.f, HandBarSlots.Num());

	// 손 슬롯 바 전체를 선명하게 키우고, 스태미나 바와 같은 화면 가운데에 맞춘다
	if (UWidget* Quickbar = GetWidgetFromName(TEXT("HB_Quickbar")))
	{
		UScaleBox* Box = WrapInScaleBox(Quickbar, HandBarScale);
		QuickbarRoot = Box ? static_cast<UWidget*>(Box) : Quickbar;
		if (UCanvasPanelSlot* BarSlot = Box ? Cast<UCanvasPanelSlot>(Box->Slot) : nullptr)
		{
			FAnchorData Layout = BarSlot->GetLayout();
			Layout.Anchors.Minimum.X = 0.5f;
			Layout.Anchors.Maximum.X = 0.5f;
			Layout.Offsets.Left = 0.f;
			Layout.Alignment.X = 0.5f;
			BarSlot->SetLayout(Layout);
			BarSlot->SetAutoSize(true);
		}
	}

	BondAmmoBar = Cast<UProgressBar>(GetWidgetFromName(TEXT("PB_BondAmmo")));
	BondSlotBG = Cast<UBorder>(GetWidgetFromName(TEXT("BG_Hand2")));
	NailSlotBG = Cast<UBorder>(GetWidgetFromName(TEXT("BG_Hand3")));
	if (BondSlotBG.IsValid())
	{
		BondSlotBrush = BondSlotBG->Background;
	}
	if (NailSlotBG.IsValid())
	{
		NailSlotBrush = NailSlotBG->Background;
	}
	NailAmmoBar = Cast<UProgressBar>(GetWidgetFromName(TEXT("PB_NailAmmo")));

	// 4·5번 칸(아이템 슬롯 위젯) 키 배지
	int32 Key = 4;
	for (UWidget* Base : { Base0, Base1 })
	{
		if (const UUserWidget* SlotWidget = Cast<UUserWidget>(Base))
		{
			if (UTextBlock* KeyText = Cast<UTextBlock>(SlotWidget->GetWidgetFromName(TEXT("TXT_KeyBadge"))))
			{
				KeyText->SetText(FText::AsNumber(Key));
			}
			if (UWidget* Badge = SlotWidget->GetWidgetFromName(TEXT("KeyBadge")))
			{
				Badge->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
		}
		++Key;
	}
}

void USOHUDWidget::UpdateAutoHide(float DeltaTime)
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const float Step = FMath::Clamp(DeltaTime * AutoHideFadeSpeed, 0.f, 1.f);

	// 손 슬롯: 손 바꾸기·탄창 변화가 있으면 다시 보인다. 배낭을 열어 둔 동안은 계속 보인다
	const ASOPlayerCharacter* Character = Cast<ASOPlayerCharacter>(GetOwningPlayerPawn());
	const int32 Selected = Character ? static_cast<int32>(Character->GetHandSlot()) : -1;
	const int32 BondMag = BondGun.IsValid() ? BondGun->GetMagazine() : -1;
	const int32 NailMag = NailGun.IsValid() ? NailGun->GetMagazine() : -1;
	if (Selected != LastHandSelected || BondMag != LastBondMagazine || NailMag != LastNailMagazine)
	{
		LastHandSelected = Selected;
		LastBondMagazine = BondMag;
		LastNailMagazine = NailMag;
		HandBarActiveTime = Now;
	}
	const ASOPlayerController* PC = Cast<ASOPlayerController>(GetOwningPlayer());
	// 든 총의 탄창이 비었으면 빨갛게 깜빡이는 칸이 보이도록 계속 띄운다
	const bool bEquippedEmpty = (BondGun.IsValid() && BondGun->IsEquipped() && BondMag <= 0)
		|| (NailGun.IsValid() && NailGun->IsEquipped() && NailMag <= 0);
	const bool bShowQuickbar = (PC && PC->IsBackpackPanelOpen()) || bEquippedEmpty || Now - HandBarActiveTime < HandBarShowTime;
	QuickbarAlpha = FMath::Lerp(QuickbarAlpha, bShowQuickbar ? 1.f : 0.f, Step);
	// 다 사라지면 아예 숨긴다 (둥근 상자 테두리는 RenderOpacity가 0이어도 남아 보여서)
	auto ApplyFade = [](UWidget* Widget, float Alpha)
	{
		Widget->SetRenderOpacity(Alpha);
		const bool bVisible = Alpha > 0.01f;
		if (bVisible != Widget->IsVisible())
		{
			Widget->SetVisibility(bVisible ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
		}
	};
	if (UWidget* Quickbar = QuickbarRoot.Get())
	{
		ApplyFade(Quickbar, QuickbarAlpha);
	}
	ApplyOutlineAlpha(QuickbarOutlines, QuickbarAlpha);

	// 스태미나: 가득 차 있고 한동안 변화가 없으면 숨긴다
	const bool bStaminaFull = LastStaminaEffectiveMax > 0.f && LastStaminaCurrent >= LastStaminaEffectiveMax - 0.5f;
	const bool bShowStamina = !bStaminaFull || Now - StaminaActiveTime < StaminaShowTime;
	StaminaAlpha = FMath::Lerp(StaminaAlpha, bShowStamina ? 1.f : 0.f, Step);
	for (const TWeakObjectPtr<UWidget>& Bar : StaminaWidgets)
	{
		if (UWidget* Widget = Bar.Get())
		{
			ApplyFade(Widget, StaminaAlpha);
		}
	}
	ApplyOutlineAlpha(StaminaOutlines, StaminaAlpha);
}

void USOHUDWidget::CreateProgressRing()
{
	UCanvasPanel* Root = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	if (!ProgressRingMaterial)
	{
		ProgressRingMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Stick_On/UI/M_SOProgressRing.M_SOProgressRing"));
	}
	if (!Root || !ProgressRingMaterial)
	{
		return; // 없으면 예전 진행 바를 쓴다
	}

	const FLinearColor Paper(FColor(0xF3, 0xE9, 0xD2));
	const FLinearColor Ink(FColor(0x3B, 0x2A, 0x1E));
	const float Radius = ProgressRingSize * 0.5f;

	// 크림 종이 원판
	FSlateBrush DiscBrush;
	DiscBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	DiscBrush.TintColor = FSlateColor(Paper);
	DiscBrush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Radius, Radius, Radius, Radius), FSlateColor(Ink), 2.5f);
	DiscBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;

	UBorder* Disc = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ProgressRingDisc"));
	Disc->SetBrush(DiscBrush);
	Disc->SetPadding(FMargin(ProgressRingSize * 0.14f));
	Disc->SetHorizontalAlignment(HAlign_Fill);
	Disc->SetVerticalAlignment(VAlign_Fill);

	// 주황 링 (머티리얼의 Progress 0~1)
	ProgressRingMID = UMaterialInstanceDynamic::Create(ProgressRingMaterial, this);
	UImage* Ring = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ProgressRingImage"));
	Ring->SetBrushFromMaterial(ProgressRingMID);
	Disc->SetContent(Ring);

	ProgressRingRoot = Disc;
	Disc->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* RingSlot = Root->AddChildToCanvas(Disc))
	{
		RingSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		RingSlot->SetAlignment(FVector2D(0.f, 0.f));
		RingSlot->SetPosition(ProgressRingOffset);
		RingSlot->SetSize(FVector2D(ProgressRingSize));
		RingSlot->SetAutoSize(false);
		RingSlot->SetZOrder(21);
	}
}

void USOHUDWidget::SetRingProgress(bool bShow, float Progress)
{
	if (!ProgressRingRoot)
	{
		return;
	}
	if (bShow != bRingShown)
	{
		bRingShown = bShow;
		ProgressRingRoot->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (ProgressRingMID)
	{
		static const FName ProgressParam(TEXT("Progress"));
		ProgressRingMID->SetScalarParameterValue(ProgressParam, FMath::Clamp(Progress, 0.f, 1.f));
	}
}

void USOHUDWidget::CreatePromptChip()
{
	UCanvasPanel* Root = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	if (!Root)
	{
		return; // 루트가 캔버스가 아니면 예전 안내 문구를 그대로 쓴다
	}

	// ── 조준점 아래 안내 칩: 크림 종이 + 갈색 마커 테두리 (경고면 빨간 테두리·글자) ──
	PromptChip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PromptChip"));
	PromptChip->SetBrush(MakeHudBrush(HudPaper, HudInk, 2.5f, FVector4(10.f, 13.f, 9.f, 12.f)));
	PromptChip->SetPadding(FMargin(10.f, 4.f, 12.f, 5.f));
	PromptChip->SetVisibility(ESlateVisibility::Collapsed);

	PromptChipRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("PromptChipRow"));
	PromptChip->SetContent(PromptChipRow);

	if (UCanvasPanelSlot* ChipSlot = Root->AddChildToCanvas(PromptChip))
	{
		ChipSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		ChipSlot->SetAlignment(FVector2D(0.5f, 0.f));
		ChipSlot->SetPosition(FVector2D(0.f, PromptChipOffsetY));
		ChipSlot->SetAutoSize(true);
		ChipSlot->SetZOrder(20);
	}

	// ── 조준점 자리의 ✓/✗ (히트마커처럼 조준점을 잠깐 대신한다) ──
	CrosshairDot = Cast<UImage>(GetWidgetFromName(TEXT("IMG_Crosshair")));
	if (UImage* Dot = CrosshairDot.Get())
	{
		CrosshairDotColor = Dot->GetColorAndOpacity();
		if (const UCanvasPanelSlot* DotSlot = Cast<UCanvasPanelSlot>(Dot->Slot))
		{
			CrosshairDotSize = DotSlot->GetSize();
		}
	}

	CrosshairMark = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("CrosshairMark"));
	CrosshairMark->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	CrosshairMark->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* MarkSlot = Root->AddChildToCanvas(CrosshairMark))
	{
		MarkSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		MarkSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		MarkSlot->SetPosition(FVector2D::ZeroVector);
		MarkSlot->SetSize(FVector2D(CrosshairMarkSize));
		MarkSlot->SetAutoSize(false);
		MarkSlot->SetZOrder(22);
	}

	// ── 화면 위쪽 가운데 파도·돌풍 경고 칩 (빨간 테두리 + 아이콘 + 짧은 글자) ──
	UHorizontalBox* HazardRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HazardRow"));
	HazardRow->SetVisibility(ESlateVisibility::HitTestInvisible);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		UBorder* Chip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Chip->SetBrush(MakeHudBrush(HudPaper, HudAlert, 3.f, FVector4(12.f, 14.f, 11.f, 13.f)));
		Chip->SetPadding(FMargin(8.f, 4.f, 12.f, 4.f));
		Chip->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		Chip->SetVisibility(ESlateVisibility::Collapsed);

		UHorizontalBox* Content = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UImage* Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		Icon->SetBrushFromTexture(Index == 0 ? Icons.Wave.Get() : Icons.Wind.Get());
		Icon->SetDesiredSizeOverride(FVector2D(HazardIconSize));
		if (UHorizontalBoxSlot* IconSlot = Content->AddChildToHorizontalBox(Icon))
		{
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		FSlateFontInfo Font = MakeHudFont(PromptChipFontSize + 3);
		if (const UTextBlock* OldPrompt = Cast<UTextBlock>(GetWidgetFromName(TEXT("TXT_Prompt"))))
		{
			Font.FontObject = OldPrompt->GetFont().FontObject; // 한글이 나오는 기존 글꼴
			Font.TypefaceFontName = OldPrompt->GetFont().TypefaceFontName;
		}
		Label->SetFont(Font);
		Label->SetText(Index == 0 ? NSLOCTEXT("SOHUD", "HazardWave", "파도!") : NSLOCTEXT("SOHUD", "HazardGust", "돌풍!"));
		Label->SetColorAndOpacity(FSlateColor(HudAlert));
		Label->SetShadowColorAndOpacity(FLinearColor::Transparent);
		if (UHorizontalBoxSlot* LabelSlot = Content->AddChildToHorizontalBox(Label))
		{
			LabelSlot->SetVerticalAlignment(VAlign_Center);
			LabelSlot->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
		}
		Chip->SetContent(Content);

		if (UHorizontalBoxSlot* ChipSlot = HazardRow->AddChildToHorizontalBox(Chip))
		{
			ChipSlot->SetPadding(FMargin(6.f, 0.f));
		}
		if (Index == 0)
		{
			HazardWaveChip = Chip;
		}
		else
		{
			HazardWindChip = Chip;
		}
	}
	if (UCanvasPanelSlot* RowSlot = Root->AddChildToCanvas(HazardRow))
	{
		RowSlot->SetAnchors(FAnchors(0.5f, 0.f));
		RowSlot->SetAlignment(FVector2D(0.5f, 0.f));
		RowSlot->SetPosition(FVector2D(0.f, HazardOffsetY));
		RowSlot->SetAutoSize(true);
		RowSlot->SetZOrder(20);
	}
}

FString USOHUDWidget::FPromptSpec::Signature() const
{
	FString Result = FString::Printf(TEXT("%d%d%d|%s"), bKeyE, bMouse, bAlert, *Label.ToString());
	for (const UTexture2D* Icon : Icons)
	{
		Result += FString::Printf(TEXT("|%p"), Icon);
	}
	return Result;
}

void USOHUDWidget::ApplyPromptSpec(const FPromptSpec& Spec)
{
	if (!PromptChip || !PromptChipRow || !WidgetTree)
	{
		return;
	}

	PromptChipRow->ClearChildren();
	if (Spec.IsEmpty())
	{
		PromptChip->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	PromptChip->SetBrush(MakeHudBrush(HudPaper, Spec.bAlert ? HudAlert : HudInk, Spec.bAlert ? 3.f : 2.5f,
		FVector4(10.f, 13.f, 9.f, 12.f)));

	// 한글이 나오는 기존 글꼴(TXT_Prompt)을 쓴다
	FSlateFontInfo Font = MakeHudFont(PromptChipFontSize);
	if (const UTextBlock* OldPrompt = Cast<UTextBlock>(GetWidgetFromName(TEXT("TXT_Prompt"))))
	{
		Font.FontObject = OldPrompt->GetFont().FontObject;
		Font.TypefaceFontName = OldPrompt->GetFont().TypefaceFontName;
	}

	auto AddItem = [this](UWidget* Item, float Gap)
	{
		const bool bFirst = PromptChipRow->GetChildrenCount() == 0;
		if (UHorizontalBoxSlot* ItemSlot = PromptChipRow->AddChildToHorizontalBox(Item))
		{
			ItemSlot->SetVerticalAlignment(VAlign_Center);
			ItemSlot->SetPadding(FMargin(bFirst ? 0.f : Gap, 0.f, 0.f, 0.f));
		}
	};
	auto MakeIcon = [this](UTexture2D* Texture)
	{
		UImage* Image = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		Image->SetBrushFromTexture(Texture);
		Image->SetDesiredSizeOverride(FVector2D(PromptIconSize));
		return Image;
	};
	auto MakeLabel = [this, &Font](const FText& Text, const FLinearColor& Color)
	{
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Label->SetFont(Font);
		Label->SetText(Text);
		Label->SetColorAndOpacity(FSlateColor(Color));
		Label->SetShadowColorAndOpacity(FLinearColor::Transparent);
		return Label;
	};

	// E 키캡: 손 슬롯 키 배지와 같은 잉크 바탕 + 종이색 글자
	if (Spec.bKeyE)
	{
		UBorder* KeyCap = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		KeyCap->SetBrush(MakeHudBrush(HudInk, HudInk, 0.f, FVector4(6.f, 6.f, 6.f, 6.f)));
		KeyCap->SetPadding(FMargin(7.f, 1.f, 7.f, 2.f));
		KeyCap->SetContent(MakeLabel(NSLOCTEXT("SOHUD", "KeyE", "E"), HudPaper));
		AddItem(KeyCap, 6.f);
	}
	if (Spec.bMouse && Icons.MouseLMB)
	{
		AddItem(MakeIcon(Icons.MouseLMB), 4.f);
	}
	for (UTexture2D* Texture : Spec.Icons)
	{
		if (Texture)
		{
			AddItem(MakeIcon(Texture), 4.f);
		}
	}
	if (!Spec.Label.IsEmpty())
	{
		AddItem(MakeLabel(Spec.Label, Spec.bAlert ? HudAlert : HudInk), 7.f);
	}

	PromptChip->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void USOHUDWidget::ShowResultBadge(bool bSuccess, const FText& Reason)
{
	const UWorld* World = GetWorld();
	if (!CrosshairMark || !World)
	{
		return;
	}
	ResultShownTime = World->GetTimeSeconds();
	bResultSuccess = bSuccess;
	ResultReason = bSuccess ? FText::GetEmpty() : Reason;
	CrosshairMark->SetBrushFromTexture(bSuccess ? Icons.MarkCheck.Get() : Icons.MarkCross.Get());
	CrosshairMark->SetVisibility(ESlateVisibility::HitTestInvisible);
	CrosshairMark->SetRenderScale(FVector2D(1.4f));
	CrosshairMark->SetRenderOpacity(1.f);
	bResultMarkShown = true;
	bHasPrompt = false; // 실패 이유 칩을 바로 다시 그리게
}

void USOHUDWidget::UpdateResultBadge()
{
	const UWorld* World = GetWorld();
	if (!CrosshairMark || !World || !bResultMarkShown)
	{
		return;
	}
	// ✓는 짧게, ✗는 이유를 읽을 시간만큼
	const float ShowTime = bResultSuccess ? FMath::Min(0.6f, NailResultShowTime) : NailResultShowTime;
	const float Elapsed = static_cast<float>(World->GetTimeSeconds() - ResultShownTime);
	if (Elapsed > ShowTime)
	{
		CrosshairMark->SetVisibility(ESlateVisibility::Collapsed);
		bResultMarkShown = false;
		ResultReason = FText::GetEmpty();
		bHasPrompt = false;
		return;
	}
	// 크게 찍혔다가 0.1초 만에 제자리, 마지막 0.2초 동안 흐려진다
	const float Pop = FMath::Clamp(Elapsed / 0.1f, 0.f, 1.f);
	CrosshairMark->SetRenderScale(FVector2D(FMath::Lerp(1.4f, 1.f, Pop)));
	CrosshairMark->SetRenderOpacity(FMath::Clamp((ShowTime - Elapsed) / 0.2f, 0.f, 1.f));
}

void USOHUDWidget::SetCrosshairState(ECrosshairState NewState)
{
	UImage* Dot = CrosshairDot.Get();
	if (!Dot || (bCrosshairStateApplied && NewState == CrosshairState))
	{
		return;
	}
	CrosshairState = NewState;
	bCrosshairStateApplied = true;

	FLinearColor Color = CrosshairDotColor;
	FVector2D Size = CrosshairDotSize;
	switch (NewState)
	{
	case ECrosshairState::Target:
		Color = HudAccent;
		Size = FVector2D(CrosshairTargetSize);
		break;
	case ECrosshairState::Alert:
		Color = HudAlert;
		Size = FVector2D(CrosshairTargetSize);
		break;
	default:
		break;
	}
	Dot->SetColorAndOpacity(Color);
	Dot->SetVisibility(NewState == ECrosshairState::Hidden ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* DotSlot = Cast<UCanvasPanelSlot>(Dot->Slot))
	{
		DotSlot->SetSize(Size);
	}
	// 둥근 점이 커져도 원이 되도록 모서리 반지름을 맞춘다
	FSlateBrush Brush = Dot->GetBrush();
	if (Brush.DrawAs == ESlateBrushDrawType::RoundedBox)
	{
		const float Radius = Size.X * 0.5f;
		Brush.OutlineSettings.CornerRadii = FVector4(Radius, Radius, Radius, Radius);
		Dot->SetBrush(Brush);
	}
}

void USOHUDWidget::CollectOutlines(UWidget* Widget, FOutlineGroup& Group)
{
	if (!Widget)
	{
		return;
	}
	if (const UBorder* Border = Cast<UBorder>(Widget))
	{
		const FSlateBrushOutlineSettings& Outline = Border->Background.OutlineSettings;
		if (Outline.Width > 0.f && Outline.Color.GetSpecifiedColor().A > 0.f)
		{
			Group.Items.Add({ Widget, Outline.Color.GetSpecifiedColor().A });
		}
	}
	else if (const UProgressBar* Bar = Cast<UProgressBar>(Widget))
	{
		const FSlateBrushOutlineSettings& Outline = Bar->GetWidgetStyle().BackgroundImage.OutlineSettings;
		if (Outline.Width > 0.f && Outline.Color.GetSpecifiedColor().A > 0.f)
		{
			Group.Items.Add({ Widget, Outline.Color.GetSpecifiedColor().A });
		}
	}

	// 슬롯 위젯(WBP_SOItemSlot) 같은 유저 위젯은 안쪽 트리까지 들어간다
	if (const UUserWidget* User = Cast<UUserWidget>(Widget))
	{
		CollectOutlines(User->WidgetTree ? User->WidgetTree->RootWidget.Get() : nullptr, Group);
	}
	else if (const UPanelWidget* Panel = Cast<UPanelWidget>(Widget))
	{
		for (int32 Index = 0; Index < Panel->GetChildrenCount(); ++Index)
		{
			CollectOutlines(Panel->GetChildAt(Index), Group);
		}
	}
}

void USOHUDWidget::ApplyOutlineAlpha(FOutlineGroup& Group, float Alpha)
{
	if (FMath::Abs(Alpha - Group.AppliedAlpha) < 0.004f)
	{
		return;
	}
	Group.AppliedAlpha = Alpha;
	for (const FOutlineFade& Item : Group.Items)
	{
		if (UBorder* Border = Cast<UBorder>(Item.Widget.Get()))
		{
			FSlateBrush Brush = Border->Background;
			FLinearColor Color = Brush.OutlineSettings.Color.GetSpecifiedColor();
			Color.A = Item.BaseAlpha * Alpha;
			Brush.OutlineSettings.Color = FSlateColor(Color);
			Border->SetBrush(Brush);
		}
		else if (UProgressBar* Bar = Cast<UProgressBar>(Item.Widget.Get()))
		{
			FProgressBarStyle Style = Bar->GetWidgetStyle();
			FLinearColor Color = Style.BackgroundImage.OutlineSettings.Color.GetSpecifiedColor();
			Color.A = Item.BaseAlpha * Alpha;
			Style.BackgroundImage.OutlineSettings.Color = FSlateColor(Color);
			Bar->SetWidgetStyle(Style);
		}
	}
}

void USOHUDWidget::UpdateEmptyFlash(UBorder* Background, const FSlateBrush& Original, bool bFlash, bool& bWasFlashing)
{
	if (!Background)
	{
		return;
	}
	if (!bFlash)
	{
		if (bWasFlashing)
		{
			// 깜빡임이 끝나면 원래 테두리로 (지금 흐린 정도는 다시 맞춘다)
			bWasFlashing = false;
			FSlateBrush Restored = Original;
			FLinearColor Color = Restored.OutlineSettings.Color.GetSpecifiedColor();
			Color.A *= QuickbarAlpha;
			Restored.OutlineSettings.Color = FSlateColor(Color);
			Background->SetBrush(Restored);
		}
		return;
	}
	bWasFlashing = true;
	const UWorld* World = GetWorld();
	const float Wave = World ? 0.5f + 0.5f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 8.f) : 1.f;
	FSlateBrush Brush = Original;
	Brush.OutlineSettings.Color = FSlateColor(FMath::Lerp(Original.OutlineSettings.Color.GetSpecifiedColor(), HudAlert, Wave));
	Brush.OutlineSettings.Width = FMath::Max(Original.OutlineSettings.Width, 3.f);
	Background->SetBrush(Brush);
}

void USOHUDWidget::CreateAmmoPanel()
{
	UCanvasPanel* Root = WidgetTree ? Cast<UCanvasPanel>(WidgetTree->RootWidget) : nullptr;
	if (!Root)
	{
		return;
	}

	auto MakeNumber = [this](int32 Size, const FLinearColor& Color)
	{
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Text->SetFont(MakeHudFont(Size));
		Text->SetColorAndOpacity(FSlateColor(Color));
		Text->SetShadowColorAndOpacity(FLinearColor::Transparent);
		return Text;
	};
	const FLinearColor InkSoft = HudInk.CopyWithNewOpacity(0.55f);

	// 종이 판 (다른 칩과 같은 크림 + 잉크 테두리)
	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("AmmoPanel"));
	Panel->SetBrush(MakeHudBrush(HudPaper, HudInk, 2.5f, FVector4(14.f, 16.f, 13.f, 15.f)));
	Panel->SetPadding(FMargin(14.f, 8.f, 16.f, 10.f));
	Panel->SetRenderTransformPivot(FVector2D(1.f, 1.f));
	Panel->SetVisibility(ESlateVisibility::Collapsed);

	// [총 아이콘] | 큰 숫자 / 용량
	//             | [아이템] 예비
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Panel->SetContent(Row);

	AmmoGunIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AmmoGunIcon"));
	AmmoGunIcon->SetDesiredSizeOverride(FVector2D(52.f, 52.f));
	if (UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(AmmoGunIcon))
	{
		IconSlot->SetVerticalAlignment(VAlign_Center);
		IconSlot->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	}

	// 아이콘과 숫자 사이 세로 구분선
	USizeBox* DividerBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	DividerBox->SetWidthOverride(2.5f);
	UBorder* Divider = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	Divider->SetBrush(MakeHudBrush(InkSoft, InkSoft, 0.f, FVector4(1.f, 1.f, 1.f, 1.f)));
	DividerBox->SetContent(Divider);
	if (UHorizontalBoxSlot* DividerSlot = Row->AddChildToHorizontalBox(DividerBox))
	{
		DividerSlot->SetVerticalAlignment(VAlign_Fill);
		DividerSlot->SetPadding(FMargin(0.f, 4.f, 12.f, 4.f));
	}

	UVerticalBox* Numbers = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	if (UHorizontalBoxSlot* NumbersSlot = Row->AddChildToHorizontalBox(Numbers))
	{
		NumbersSlot->SetVerticalAlignment(VAlign_Center);
	}

	UHorizontalBox* MagRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AmmoMagText = MakeNumber(34, HudInk);
	AmmoMagText->SetRenderTransformPivot(FVector2D(1.f, 1.f));
	AmmoCapText = MakeNumber(16, InkSoft);
	if (UHorizontalBoxSlot* MagSlot = MagRow->AddChildToHorizontalBox(AmmoMagText))
	{
		MagSlot->SetVerticalAlignment(VAlign_Bottom);
	}
	if (UHorizontalBoxSlot* CapSlot = MagRow->AddChildToHorizontalBox(AmmoCapText))
	{
		CapSlot->SetVerticalAlignment(VAlign_Bottom);
		CapSlot->SetPadding(FMargin(4.f, 0.f, 0.f, 6.f));
	}
	if (UVerticalBoxSlot* MagRowSlot = Numbers->AddChildToVerticalBox(MagRow))
	{
		MagRowSlot->SetHorizontalAlignment(HAlign_Right);
	}

	UHorizontalBox* ReserveRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AmmoReserveIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AmmoReserveIcon"));
	AmmoReserveIcon->SetDesiredSizeOverride(FVector2D(20.f, 20.f));
	AmmoReserveText = MakeNumber(15, HudInk);
	if (UHorizontalBoxSlot* ReserveIconSlot = ReserveRow->AddChildToHorizontalBox(AmmoReserveIcon))
	{
		ReserveIconSlot->SetVerticalAlignment(VAlign_Center);
	}
	if (UHorizontalBoxSlot* ReserveTextSlot = ReserveRow->AddChildToHorizontalBox(AmmoReserveText))
	{
		ReserveTextSlot->SetVerticalAlignment(VAlign_Center);
		ReserveTextSlot->SetPadding(FMargin(4.f, 0.f, 0.f, 0.f));
	}
	if (UVerticalBoxSlot* ReserveRowSlot = Numbers->AddChildToVerticalBox(ReserveRow))
	{
		ReserveRowSlot->SetHorizontalAlignment(HAlign_Right);
		ReserveRowSlot->SetPadding(FMargin(0.f, -2.f, 0.f, 0.f));
	}

	AmmoPanel = Panel;
	if (UCanvasPanelSlot* PanelSlot = Root->AddChildToCanvas(Panel))
	{
		PanelSlot->SetAnchors(FAnchors(1.f, 1.f));
		PanelSlot->SetAlignment(FVector2D(1.f, 1.f));
		PanelSlot->SetPosition(FVector2D(-AmmoPanelMargin.X, -AmmoPanelMargin.Y));
		PanelSlot->SetAutoSize(true);
		PanelSlot->SetZOrder(15);
	}
}

int32 USOHUDWidget::CountReserve(bool bNail) const
{
	int64 Total = 0;
	for (const USOInventoryComponent* Inventory : { PlayerInventory.Get(), BackpackInventory.Get() })
	{
		if (!Inventory)
		{
			continue;
		}
		for (const FInventorySlot& InvSlot : Inventory->GetInventorySlots())
		{
			const FSOItemData* ItemData = InvSlot.IsEmpty() ? nullptr : Inventory->FindItemData(InvSlot.ItemID);
			if (!ItemData)
			{
				continue;
			}
			if (bNail && USONailGunComponent::IsNailItem(ItemData))
			{
				Total += InvSlot.Quantity;
			}
			else if (!bNail && ItemData->bIsJointItem && ItemData->bConsumeRemaining && ItemData->MaxRemainingAmount > 0)
			{
				// 본드건 충전과 같은 계산: 맨 위 한 개의 남은 양 + 나머지 개수 × 가득 찬 양
				Total += static_cast<int64>(InvSlot.RemainingAmount)
					+ static_cast<int64>(FMath::Max(InvSlot.Quantity - 1, 0)) * ItemData->MaxRemainingAmount;
			}
		}
	}
	return static_cast<int32>(FMath::Min<int64>(Total, MAX_int32));
}

void USOHUDWidget::UpdateAmmoPanel(float DeltaTime)
{
	if (!AmmoPanel)
	{
		return;
	}

	const USOBondGunComponent* Gun = BondGun.Get();
	const USONailGunComponent* Nail = NailGun.Get();
	const bool bBond = Gun && Gun->IsEquipped();
	const bool bNail = !bBond && Nail && Nail->IsEquipped();
	const bool bShow = bBond || bNail;

	// 나타나고 사라지기 (오른쪽 아래에서 살짝 떠오르며)
	AmmoAlpha = FMath::FInterpTo(AmmoAlpha, bShow ? 1.f : 0.f, DeltaTime, 14.f);
	if (AmmoAlpha < 0.01f && !bShow)
	{
		if (AmmoPanel->GetVisibility() != ESlateVisibility::Collapsed)
		{
			AmmoPanel->SetVisibility(ESlateVisibility::Collapsed);
		}
		AmmoAppliedAlpha = -1.f; // 다시 나타날 때 처음부터 적용
		return;
	}
	if (AmmoPanel->GetVisibility() != ESlateVisibility::HitTestInvisible)
	{
		AmmoPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (FMath::Abs(AmmoAlpha - AmmoAppliedAlpha) > 0.002f)
	{
		AmmoAppliedAlpha = AmmoAlpha;
		AmmoPanel->SetRenderOpacity(AmmoAlpha);
		ApplyOutlineAlpha(AmmoOutlines, AmmoAlpha);
		AmmoPanel->SetRenderTranslation(FVector2D(0.f, (1.f - AmmoAlpha) * 12.f));
	}

	if (!bShow)
	{
		return; // 사라지는 동안은 마지막 숫자를 그대로 둔다
	}

	const int32 Kind = bNail ? 1 : 0;
	const int32 Mag = bNail ? Nail->GetMagazine() : Gun->GetMagazine();
	const int32 Cap = bNail ? Nail->GetMagazineCapacity() : Gun->GetMagazineCapacity();
	if (bAmmoReserveDirty)
	{
		bAmmoReserveDirty = false;
		CachedReserve[0] = CountReserve(false);
		CachedReserve[1] = CountReserve(true);
	}
	const int32 Reserve = CachedReserve[bNail ? 1 : 0];

	if (Kind != LastAmmoKind)
	{
		AmmoGunIcon->SetBrushFromTexture(bNail ? Icons.NailGun.Get() : Icons.BondGun.Get());
		AmmoReserveIcon->SetBrushFromTexture(bNail ? Icons.NailItem.Get() : Icons.BondItem.Get());
		LastAmmoMag = -1; // 숫자를 다시 그리되 튀지는 않게
	}

	if (Mag != LastAmmoMag || Cap != LastAmmoCap || Kind != LastAmmoKind)
	{
		if (LastAmmoMag >= 0 && Kind == LastAmmoKind && Mag != LastAmmoMag)
		{
			AmmoPunch = 1.f; // 쏘거나 충전하면 숫자가 톡 튄다
		}
		const float Fraction = Cap > 0 ? static_cast<float>(Mag) / Cap : 0.f;
		const FLinearColor MagColor = Mag <= 0 ? HudAlert
			: (Fraction <= AmmoLowFraction ? HudAccent : HudInk);
		AmmoMagText->SetText(FText::AsNumber(Mag));
		AmmoMagText->SetColorAndOpacity(FSlateColor(MagColor));
		AmmoCapText->SetText(FText::Format(NSLOCTEXT("SOHUD", "AmmoCap", "/ {0}"), FText::AsNumber(Cap)));
		LastAmmoMag = Mag;
		LastAmmoCap = Cap;
	}

	if (Reserve != LastAmmoReserve || Kind != LastAmmoKind)
	{
		AmmoReserveText->SetText(FText::AsNumber(Reserve));
		AmmoReserveText->SetColorAndOpacity(FSlateColor(Reserve <= 0 ? HudAlert : HudInk));
		LastAmmoReserve = Reserve;
	}
	LastAmmoKind = Kind;

	if (AmmoPunch > 0.f)
	{
		AmmoPunch = FMath::Max(0.f, AmmoPunch - DeltaTime * 8.f);
		AmmoMagText->SetRenderScale(FVector2D(1.f + 0.18f * AmmoPunch));
	}
}

void USOHUDWidget::UpdateHandBar(float DeltaTime)
{
	if (HandBarSlots.Num() == 0)
	{
		return;
	}

	// 지금 손에 든 칸 (ESOHandSlot 순서 = 키 1~5)
	const ASOPlayerCharacter* Character = Cast<ASOPlayerCharacter>(GetOwningPlayerPawn());
	const int32 Selected = Character ? static_cast<int32>(Character->GetHandSlot()) : 0;

	const float Alpha = FMath::Clamp(DeltaTime * HandSlotAnimSpeed, 0.f, 1.f);
	for (int32 Index = 0; Index < HandBarSlots.Num(); ++Index)
	{
		UWidget* BarSlot = HandBarSlots[Index].Get();
		if (!BarSlot)
		{
			continue;
		}
		const float Target = Index == Selected ? 1.f : 0.f;
		float& Blend = HandSlotBlend[Index];
		if (Blend == Target)
		{
			continue;
		}
		Blend = FMath::Abs(Blend - Target) < 0.002f ? Target : FMath::Lerp(Blend, Target, Alpha);

		FWidgetTransform Transform;
		Transform.Translation = FVector2D(0.f, -HandSlotLift * Blend);
		Transform.Angle = HandSlotTilt * Blend;
		BarSlot->SetRenderTransform(Transform);
		BarSlot->SetRenderOpacity(FMath::Lerp(HandSlotDimOpacity, 1.f, Blend));
	}

	// 든 총의 탄창이 비면 그 칸(2·3번) 테두리를 빨갛게 깜빡인다 (글자 안내 대신)
	UpdateEmptyFlash(BondSlotBG.Get(), BondSlotBrush, BondGun.IsValid() && BondGun->IsEquipped() && BondGun->GetMagazine() <= 0, bBondSlotFlashing);
	UpdateEmptyFlash(NailSlotBG.Get(), NailSlotBrush, NailGun.IsValid() && NailGun->IsEquipped() && NailGun->GetMagazine() <= 0, bNailSlotFlashing);

	// 본드건·네일건 탄창 잔량
	if (UProgressBar* Bar = BondAmmoBar.Get())
	{
		const USOBondGunComponent* Gun = BondGun.Get();
		const float Capacity = Gun ? static_cast<float>(Gun->GetMagazineCapacity()) : 0.f;
		Bar->SetPercent(Capacity > 0.f ? FMath::Clamp(Gun->GetMagazine() / Capacity, 0.f, 1.f) : 0.f);
	}
	if (UProgressBar* Bar = NailAmmoBar.Get())
	{
		const USONailGunComponent* Nail = NailGun.Get();
		const float Capacity = Nail ? static_cast<float>(Nail->GetMagazineCapacity()) : 0.f;
		Bar->SetPercent(Capacity > 0.f ? FMath::Clamp(Nail->GetMagazine() / Capacity, 0.f, 1.f) : 0.f);
	}
}

UScaleBox* USOHUDWidget::WrapInScaleBox(UWidget* Group, float Scale)
{
	UCanvasPanelSlot* OldSlot = Group ? Cast<UCanvasPanelSlot>(Group->Slot) : nullptr;
	UCanvasPanel* Canvas = OldSlot ? Cast<UCanvasPanel>(OldSlot->Parent) : nullptr;
	if (!Canvas || !WidgetTree)
	{
		return nullptr; // 캔버스 바로 아래가 아니면 그대로 둔다
	}

	// 원래 자리(앵커·위치·정렬·자동 크기·ZOrder)를 기억했다가 ScaleBox에 그대로 준다
	const FAnchorData Layout = OldSlot->GetLayout();
	const bool bAutoSize = OldSlot->GetAutoSize();
	const int32 ZOrder = OldSlot->GetZOrder();

	UScaleBox* Box = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(),
		FName(*FString::Printf(TEXT("SB_%s"), *Group->GetName())));
	Box->SetStretch(EStretch::UserSpecified);
	Box->SetUserSpecifiedScale(Scale);
	Box->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	Canvas->RemoveChild(Group);
	if (UCanvasPanelSlot* NewSlot = Canvas->AddChildToCanvas(Box))
	{
		NewSlot->SetLayout(Layout);
		NewSlot->SetAutoSize(bAutoSize);
		NewSlot->SetZOrder(ZOrder);
	}
	Box->AddChild(Group);
	return Box;
}

void USOHUDWidget::NormalizeHintIcons(UWidget* Group)
{
	if (!WidgetTree || !Group)
	{
		return;
	}
	WidgetTree->ForWidgetAndChildren(Group, [this](UWidget* Widget)
	{
		UImage* Image = Cast<UImage>(Widget);
		const UObject* Resource = Image ? Image->GetBrush().GetResourceObject() : nullptr;
		if (!Resource)
		{
			return;
		}
		const bool bMouse = Resource->GetName().Contains(TEXT("Mouse_"));
		Image->SetDesiredSizeOverride(bMouse ? HintMouseIconSize : HintActionIconSize);
	});
}

UWidget* USOHUDWidget::GetHintGroup(EControlHint Hint) const
{
	switch (Hint)
	{
	case EControlHint::Carry: return CarryHints.Get();
	case EControlHint::Rotate: return RotateHints.Get();
	case EControlHint::Support: return SupportHints.Get();
	default: return nullptr;
	}
}

void USOHUDWidget::UpdateControlHints(float DeltaTime)
{
	const USOMaterialInteractionComponent* Interaction = MaterialInteraction.Get();
	const ASOPlayerCharacter* Character = Cast<ASOPlayerCharacter>(GetOwningPlayerPawn());
	const bool bCarrying = Interaction && Interaction->GetCarriedMaterial();

	// 지금 보여 줄 그룹: 받치는 중 > 우클릭 회전 중 > 들고 있음
	EControlHint Desired = EControlHint::None;
	if (Interaction && Interaction->IsSupporting())
	{
		Desired = EControlHint::Support;
	}
	else if (bCarrying && Character && Character->IsCarryRotateHeld())
	{
		Desired = EControlHint::Rotate;
	}
	else if (bCarrying)
	{
		Desired = EControlHint::Carry;
	}

	// 위젯이 없는 그룹은 보여 주지 않는다 (그 경우 안내 문구가 대신한다)
	if (!GetHintGroup(Desired))
	{
		Desired = EControlHint::None;
	}

	if (Desired != ActiveHint)
	{
		if (UWidget* Old = GetHintGroup(ActiveHint))
		{
			Old->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (UWidget* New = GetHintGroup(Desired))
		{
			New->SetVisibility(ESlateVisibility::HitTestInvisible);
			New->SetRenderScale(FVector2D(HintPopStartScale));
		}
		ActiveHint = Desired;
		HintPopElapsed = 0.f;
	}

	// "톡" 튀어나오기: 시작 크기 → 최대 크기(60% 지점) → 1
	UWidget* Group = GetHintGroup(ActiveHint);
	if (!Group || HintPopElapsed >= HintPopTime)
	{
		return;
	}
	HintPopElapsed = FMath::Min(HintPopElapsed + DeltaTime, HintPopTime);
	const float T = HintPopElapsed / HintPopTime;
	const float Scale = T < 0.6f
		? FMath::Lerp(HintPopStartScale, HintPopPeakScale, FMath::Sin(T / 0.6f * HALF_PI))
		: FMath::Lerp(HintPopPeakScale, 1.f, (T - 0.6f) / 0.4f);
	Group->SetRenderScale(FVector2D(Scale));
}

void USOHUDWidget::BindPawn(APawn* Pawn)
{
	UnbindInventory();
	UnbindMaterialInteraction();
	ResetCachedState();

	if (IsValid(Pawn))
	{
		PlayerInventory = Pawn->FindComponentByClass<USOInventoryComponent>();
	}

	if (USOInventoryComponent* Inventory = PlayerInventory.Get())
	{
		Inventory->OnInventorySlotsChanged.AddDynamic(
			this,
			&USOHUDWidget::RefreshInventory
		);
	}

	BindMaterialInteraction(Pawn);

	RefreshInventory();
	PushSupportState();
}

void USOHUDWidget::SetStamina(float Current, float EffectiveMax, float BaseMax)
{
	const float MaxFraction = BaseMax > 0.f ? FMath:: Clamp(EffectiveMax / BaseMax, 0.f, 1.f) : 0.f;
	const float CurrentFraction = BaseMax > 0.f ? FMath::Clamp(Current / BaseMax, 0.f, MaxFraction) : 0.f;

	ApplyStamina(CurrentFraction, MaxFraction);
}

FText USOHUDWidget::GetJoinRejectText(EJoinRejectReason Reason)
{
	// 조준점 아래 칩에 들어가므로 짧게
	switch (Reason)
	{
	case EJoinRejectReason::NoTarget:     return NSLOCTEXT("SOHUD", "JoinNoTargetS", "받친 판자 없음");
	case EJoinRejectReason::Busy:         return NSLOCTEXT("SOHUD", "JoinBusyS", "지금은 안 돼요");
	case EJoinRejectReason::NotSupported: return NSLOCTEXT("SOHUD", "JoinNotSupportedS", "먼저 받치세요");
	case EJoinRejectReason::InvalidItem:  return NSLOCTEXT("SOHUD", "JoinInvalidItemS", "재료 없음");
	case EJoinRejectReason::NotEnough:    return NSLOCTEXT("SOHUD", "JoinNotEnoughS", "재료 부족");
	case EJoinRejectReason::NoSurface:    return NSLOCTEXT("SOHUD", "JoinNoSurfaceS", "붙일 면 없음");
	case EJoinRejectReason::SlotBusy:     return NSLOCTEXT("SOHUD", "JoinSlotBusyS", "다른 작업 중");
	case EJoinRejectReason::TooEarly:     return NSLOCTEXT("SOHUD", "JoinTooEarlyS", "더 길게 누르세요");
	case EJoinRejectReason::Interrupted:  return NSLOCTEXT("SOHUD", "JoinInterruptedS", "중단됨");
	case EJoinRejectReason::HasRider:     return NSLOCTEXT("SOHUD", "HasRiderS", "위에 사람 있음");
	default:                              return FText::GetEmpty();
	}
}

FText USOHUDWidget::GetNailShotResultText(ESONailShotResult Result)
{
	switch (Result)
	{
	case ESONailShotResult::NoPlank:    return NSLOCTEXT("SOHUD", "NailNoPlankS", "판자를 맞히세요");
	case ESONailShotResult::PlankFixed: return NSLOCTEXT("SOHUD", "NailPlankFixedS", "이미 고정됨");
	case ESONailShotResult::NoSurface:  return NSLOCTEXT("SOHUD", "NailNoSurfaceS", "뒤에 벽 없음");
	case ESONailShotResult::BadSurface: return NSLOCTEXT("SOHUD", "NailBadSurfaceS", "박을 수 없는 곳");
	default:                            return FText::GetEmpty();
	}
}

void USOHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	DirectorSearchCooldown -= InDeltaTime;

	UpdateStamina();
	UpdateHazards();
	UpdateControlHints(InDeltaTime);
	UpdateHandBar(InDeltaTime);
	UpdateAutoHide(InDeltaTime);
	UpdateJoinAndPrompt();
	UpdateResultBadge();
	UpdateAmmoPanel(InDeltaTime);
	UpdateTeammateBackpack();
}

void USOHUDWidget::NativeDestruct()
{
	UnbindInventory();
	UnbindMaterialInteraction();
	if (BackpackPanel)
	{
		BackpackPanel->RemoveFromParent();
		BackpackPanel = nullptr;
	}
	Super::NativeDestruct();
}

void USOHUDWidget::ResetCachedState()
{
	LastStaminaCurrent = -1.f;
	LastStaminaEffectiveMax = -1.f;
	bHasHazardState = false;
	bLastJoining = false;
	LastJoinProgress = -1.f;
	bHasPrompt = false;
	LastPrompt.Reset();
}

// 스태미나는 로컬 PlayerState에서 계산되므로 로컬 값을 그대로 읽음
void USOHUDWidget::UpdateStamina()
{
	ASOPlayerState* PS = GetOwningPlayerState<ASOPlayerState>();
	if (!PS)
	{
		return;
	}

	const float BaseMax = PS->GetMaxStamina();
	const float EffectiveMax = PS->GetEffectiveMaxStamina();
	const float Current = PS->GetCurrentStamina();

	if (FMath::Abs(Current - LastStaminaCurrent) < StaminaEpsilon
		&& FMath::Abs(EffectiveMax - LastStaminaEffectiveMax) < StaminaEpsilon)
	{
		return;
	}

	LastStaminaCurrent = Current;
	LastStaminaEffectiveMax = EffectiveMax;
	if (const UWorld* World = GetWorld())
	{
		StaminaActiveTime = World->GetTimeSeconds(); // 변하는 동안은 스태미나 바를 보인다
	}
	SetStamina(Current, EffectiveMax, BaseMax);
}

// 파도/돌풍 디렉터는 클라이언트에서도 같은 시간표로 Tick하므로 로컬에서 읽어도 서버와 맞음
void USOHUDWidget::UpdateHazards()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if ((!WaveDirector.IsValid() || !WindDirector.IsValid()) && DirectorSearchCooldown <= 0.f)
	{
		DirectorSearchCooldown = DirectorSearchInterval;
		if (!WaveDirector.IsValid())
		{
			TActorIterator<ASOWaveDirector> It(World);
			WaveDirector = It ? *It : nullptr;
		}
		if (!WindDirector.IsValid())
		{
			TActorIterator<ASOWindDirector> It(World);
			WindDirector = It ? *It : nullptr;
		}
	}

	const ASOWaveDirector* Wave = WaveDirector.Get();
	const ASOWindDirector* Wind = WindDirector.Get();

	const bool bWave = Wave && Wave->IsWarningActive();
	const bool bGust = Wind && (Wind->IsWarningActive() || (bGustWarningIncludesActiveGust && Wind->IsGustActive()));

	// 경고 칩은 살짝 맥박치듯 커졌다 작아진다
	if ((bWave || bGust) && HazardWaveChip && HazardWindChip)
	{
		const float Pulse = 1.f + 0.06f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 6.f);
		HazardWaveChip->SetRenderScale(FVector2D(Pulse));
		HazardWindChip->SetRenderScale(FVector2D(Pulse));
	}

	if (bHasHazardState && bWave == bLastWaveWarning && bGust == bLastGustWarning)
	{
		return;
	}

	bHasHazardState = true;
	bLastWaveWarning = bWave;
	bLastGustWarning = bGust;
	if (HazardWaveChip && HazardWindChip)
	{
		HazardWaveChip->SetVisibility(bWave ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		HazardWindChip->SetVisibility(bGust ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	else
	{
		SetHazardWarnings(bWave, bGust); // 예전 글자 배지
	}
}

void USOHUDWidget::UpdateJoinAndPrompt()
{
	const USOMaterialInteractionComponent* Interaction = MaterialInteraction.Get();
	const USOBondGunComponent* Gun = BondGun.Get();
	const USONailGunComponent* Nail = NailGun.Get();

	// 접합 게이지: 기존 E 접합 또는 본드건 분사 진행도 중 진행 중인 쪽을 보여 준다
	const bool bLegacyJoining = Interaction && Interaction->IsJoining();
	const bool bDismantling = Interaction && Interaction->IsDismantling();
	const bool bBondJoining = Gun && Gun->IsSpraying() && Gun->GetSprayProgress() > 0.f;
	const bool bJoining = bLegacyJoining || bDismantling || bBondJoining;
	const float Progress = bLegacyJoining ? Interaction->GetJoinProgress()
		: bDismantling ? Interaction->GetDismantleProgress()
		: (bBondJoining ? Gun->GetSprayProgress() : 0.f);

	if (bJoining != bLastJoining || (bJoining && FMath::Abs(Progress - LastJoinProgress) >= JoinProgressEpsilon))
	{
		bLastJoining = bJoining;
		LastJoinProgress = Progress;
		if (ProgressRingRoot)
		{
			// 진행 링을 쓰면 예전 진행 바는 숨겨 둔다
			SetRingProgress(bJoining, Progress);
			OnJoinProgressUpdated(false, 0.f);
		}
		else
		{
			OnJoinProgressUpdated(bJoining, Progress);
		}
	}

	// ── 안내 칩 고르기 (아이콘 + 짧은 글자) ──
	FPromptSpec Spec;
	ECrosshairState Crosshair = ECrosshairState::Normal;
	const UWorld* PromptWorld = GetWorld();
	const double Now = PromptWorld ? PromptWorld->GetTimeSeconds() : 0.0;
	const bool bRiderBlockedRecent = Now - LastRiderBlockedTime <= RiderBlockedShowTime;

	// 방금 쏜 못 결과: 조준점 자리에 ✓ / ✗ (+ 실패 이유)
	if (Nail && Nail->GetLastShotTime() != LastSeenNailShotTime)
	{
		LastSeenNailShotTime = Nail->GetLastShotTime();
		const ESONailShotResult Result = Nail->GetLastShotResult();
		if (Result != ESONailShotResult::None && Now - LastSeenNailShotTime <= NailResultShowTime)
		{
			ShowResultBadge(Result == ESONailShotResult::Nailed, GetNailShotResultText(Result));
		}
	}

	// 본드를 뿌리는 중이면 조준점으로만 알려 준다: 이음새면 주황, 아니면 빨강
	if (Gun && Gun->IsEquipped() && Gun->IsSpraying())
	{
		Crosshair = Gun->HasSprayTarget() ? ECrosshairState::Target : ECrosshairState::Alert;
	}

	if (Interaction)
	{
		const bool bBusy = bLegacyJoining || bDismantling || Interaction->GetCarriedMaterial() || Interaction->IsSupporting()
			|| (Gun && Gun->IsSpraying());

		if (bResultMarkShown && !ResultReason.IsEmpty())
		{
			// 실패 이유를 가장 먼저 (조준점에는 ✗)
			Spec.Label = ResultReason;
			Spec.bAlert = true;
		}
		else if (bRiderBlockedRecent)
		{
			Spec.Icons = { Icons.Rider.Get() };
			Spec.Label = NSLOCTEXT("SOHUD", "HasRiderS", "위에 사람 있음");
			Spec.bAlert = true;
		}
		else if (bBusy)
		{
			// 들기·받치기·접합·해체·분사 중: 손그림 힌트 그룹과 진행 링이 대신한다
		}
		else if (const ASOMaterial* Target = Interaction->FindDismantleTarget())
		{
			// 고정된 판자를 조준: 어떤 손이든 E 길게로 해체할 수 있으므로 총 안내보다 먼저
			Spec.bKeyE = true;
			Crosshair = ECrosshairState::Target;
			if (Target->WillBreakOnDismantle())
			{
				Spec.Icons = { Icons.Break.Get() };
				Spec.Label = NSLOCTEXT("SOHUD", "DismantleBreakS", "길게 · 해체 (부서짐)");
				Spec.bAlert = true;
			}
			else
			{
				Spec.Icons = { Icons.Dismantle.Get() };
				Spec.Label = FText::Format(NSLOCTEXT("SOHUD", "DismantleAimS", "길게 · 해체 {0}회 남음"),
					FText::AsNumber(FMath::Max(0, Target->GetMaxShortenCount() - Target->GetDismantleCount())));
			}
		}
		else if (Gun && Gun->IsEquipped())
		{
			// 빈 탄창은 오른쪽 아래 탄창 패널(빨간 0)과 2번 칸 깜빡임으로 알린다
		}
		else if (Nail && Nail->IsEquipped())
		{
			if (Nail->GetMagazine() > 0)
			{
				Spec.bMouse = true;
				Spec.Icons = { Icons.NailShoot.Get() };
				Spec.Label = NSLOCTEXT("SOHUD", "NailEquippedS", "판자 고정");
			}
		}
		else if (const FSOItemData* HeldItem = GetHeldItemData())
		{
			// 손에 본드·못 아이템: [좌클릭][총] 충전
			if (Gun && HeldItem->bIsJointItem && HeldItem->bConsumeRemaining)
			{
				Spec.bMouse = true;
				Spec.Icons = { Icons.BondGun.Get() };
				Spec.Label = NSLOCTEXT("SOHUD", "BondRefillS", "본드건 충전");
			}
			else if (Nail && USONailGunComponent::IsNailItem(HeldItem))
			{
				Spec.bMouse = true;
				Spec.Icons = { Icons.NailGun.Get() };
				Spec.Label = NSLOCTEXT("SOHUD", "NailRefillS", "네일건 충전");
			}
		}
	}

	// 조준점은 항상 보인다 (✓/✗ 는 그 위에 겹쳐 그린다)
	SetCrosshairState(Crosshair);

	const FString Signature = Spec.Signature();
	if (bHasPrompt && Signature == LastPrompt)
	{
		return;
	}

	bHasPrompt = true;
	LastPrompt = Signature;

	ApplyPromptSpec(Spec);
	SetInteractionPrompt(FText::GetEmpty()); // 예전 글자 알약은 쓰지 않는다
}

void USOHUDWidget::BindMaterialInteraction(APawn* Pawn)
{
	BondGun = IsValid(Pawn) ? Pawn->FindComponentByClass<USOBondGunComponent>() : nullptr;
	NailGun = IsValid(Pawn) ? Pawn->FindComponentByClass<USONailGunComponent>() : nullptr;
	LastSeenNailShotTime = NailGun.IsValid() ? NailGun->GetLastShotTime() : -1.0;

	USOMaterialInteractionComponent* Interaction = IsValid(Pawn) ? Pawn->FindComponentByClass<USOMaterialInteractionComponent>() : nullptr;
	MaterialInteraction = Interaction;
	if (!Interaction)
	{
		return;
	}

	Interaction->OnSupportChanged.AddUniqueDynamic(this, &USOHUDWidget::NativeOnSupportChanged);
	Interaction->OnSupportReachWarningChanged.AddUniqueDynamic(this, &USOHUDWidget::NativeOnSupportReachWarningChanged);
	Interaction->OnSupportResumeBlockedByRider.AddUniqueDynamic(this, &USOHUDWidget::NativeOnSupportBlockedByRider);
	Interaction->OnJoinRejected.AddUniqueDynamic(this, &USOHUDWidget::NativeOnJoinRejected);
}

void USOHUDWidget::UnbindMaterialInteraction()
{
	if (USOMaterialInteractionComponent* Interaction = MaterialInteraction.Get())
	{
		Interaction->OnSupportChanged.RemoveDynamic(this, &USOHUDWidget::NativeOnSupportChanged);
		Interaction->OnSupportReachWarningChanged.RemoveDynamic(this, &USOHUDWidget::NativeOnSupportReachWarningChanged);
		Interaction->OnSupportResumeBlockedByRider.RemoveDynamic(this, &USOHUDWidget::NativeOnSupportBlockedByRider);
		Interaction->OnJoinRejected.RemoveDynamic(this, &USOHUDWidget::NativeOnJoinRejected);
	}
	MaterialInteraction.Reset();
	BondGun.Reset();
	NailGun.Reset();
}

void USOHUDWidget::PushSupportState()
{
	const USOMaterialInteractionComponent* Interaction = MaterialInteraction.Get();
	OnSupportStateUpdated(
		Interaction && Interaction->IsSupporting(),
		Interaction && Interaction->IsSupportReachWarningActive()
	);
}

void USOHUDWidget::NativeOnSupportChanged(bool bIsSupporting)
{
	PushSupportState();
}

void USOHUDWidget::NativeOnSupportReachWarningChanged(bool bWarningActive)
{
	PushSupportState();
}

void USOHUDWidget::NativeOnSupportBlockedByRider()
{
	if (const UWorld* World = GetWorld())
	{
		LastRiderBlockedTime = World->GetTimeSeconds();
	}
	if (!PromptChip)
	{
		OnSupportBlockedByRider(); // 예전 글자 안내
	}
}

void USOHUDWidget::NativeOnJoinRejected(EJoinRejectReason Reason)
{
	if (!PromptChip)
	{
		OnJoinRejectedNotice(Reason, GetJoinRejectText(Reason)); // 예전 글자 토스트
		return;
	}

	// 사람이 올라타 있으면 [사람] 위에 사람 있음 칩, 나머지 실패는 조준점 ✗ + 이유
	if (Reason == EJoinRejectReason::HasRider)
	{
		if (const UWorld* World = GetWorld())
		{
			LastRiderBlockedTime = World->GetTimeSeconds();
		}
	}
	else if (Reason != EJoinRejectReason::None)
	{
		ShowResultBadge(false, GetJoinRejectText(Reason));
	}
}

const FSOItemData* USOHUDWidget::GetHeldItemData() const
{
	// 키 4·5로 손에 든 아이템의 DT_Item 데이터. 아이템을 들고 있지 않으면 nullptr
	const ASOPlayerCharacter* Character = Cast<ASOPlayerCharacter>(GetOwningPlayerPawn());
	if (!Character)
	{
		return nullptr;
	}

	const ESOHandSlot Hand = Character->GetHandSlot();
	const int32 SlotIndex = Hand == ESOHandSlot::Item0 ? 0 : (Hand == ESOHandSlot::Item1 ? 1 : INDEX_NONE);
	const USOInventoryComponent* Inventory = PlayerInventory.Get();
	const FInventorySlot* HeldSlot = (Inventory && SlotIndex != INDEX_NONE) ? Inventory->GetSlot(SlotIndex) : nullptr;
	return (HeldSlot && !HeldSlot->IsEmpty()) ? Inventory->FindItemData(HeldSlot->ItemID) : nullptr;
}

void USOHUDWidget::SetBackpackOpen(bool bOpen)
{
	// 배낭을 메고 있지 않으면 열지 않는다
	const USOInventoryComponent* Inventory = PlayerInventory.Get();
	const bool bHasBackpack = Inventory && IsValid(Inventory->GetEquippedBackpack());
	bBackpackOpen = bOpen && bHasBackpack;

	// 패널은 하나라서 내 배낭을 열고 닫을 때 팀원 배낭은 닫는다 (Tab으로 팀원 배낭도 닫힘)
	bViewingTeammateBackpack = false;
	TeammateBackpackInventory.Reset();
	TeammatePawn.Reset();

	RefreshInventory();
}

void USOHUDWidget::OpenTeammateBackpack(APawn* Teammate)
{
	const USOInventoryComponent* TeammateInventory = Teammate ? Teammate->FindComponentByClass<USOInventoryComponent>() : nullptr;
	ASOBackpack* Backpack = TeammateInventory ? TeammateInventory->GetEquippedBackpack() : nullptr;
	USOInventoryComponent* BackpackInv = IsValid(Backpack) ? Backpack->GetInventoryComponent() : nullptr;
	if (!BackpackInv)
	{
		return;
	}

	bBackpackOpen = false;
	bViewingTeammateBackpack = true;
	TeammateBackpackInventory = BackpackInv;
	TeammatePawn = Teammate;
	RefreshInventory();
}

void USOHUDWidget::CloseTeammateBackpack()
{
	if (!bViewingTeammateBackpack)
	{
		return;
	}

	bViewingTeammateBackpack = false;
	TeammateBackpackInventory.Reset();
	TeammatePawn.Reset();
	RefreshInventory();

	if (ASOPlayerController* PC = Cast<ASOPlayerController>(GetOwningPlayer()))
	{
		PC->ApplyGameInputMode();
	}
}

void USOHUDWidget::UpdateTeammateBackpack()
{
	if (!bViewingTeammateBackpack)
	{
		return;
	}

	// 팀원이 나가거나 배낭이 사라졌으면 약참조가 비어 있다
	USOInventoryComponent* BackpackInv = TeammateBackpackInventory.Get();
	if (!BackpackInv)
	{
		CloseTeammateBackpack();
		return;
	}

	const APawn* Teammate = TeammatePawn.Get();
	const APawn* MyPawn = GetOwningPlayerPawn();
	const USOInventoryComponent* TeammateInventory = Teammate ? Teammate->FindComponentByClass<USOInventoryComponent>() : nullptr;
	const ASOBackpack* Backpack = TeammateInventory ? TeammateInventory->GetEquippedBackpack() : nullptr;
	const USOInventoryComponent* MyInventory = PlayerInventory.Get();

	// 팀원이 배낭을 벗었거나 다른 배낭으로 바뀌었으면 닫는다
	bool bKeepOpen = MyPawn && MyInventory && IsValid(Backpack) && Backpack->GetInventoryComponent() == BackpackInv;

	// 서버가 허용하는 거리(CanAccessInventory)를 벗어나면 닫는다. 같은 기준이라 열려 있는 동안은 드래그가 서버에서 거절되지 않는다
	if (bKeepOpen)
	{
		const float MaxDistance = MyInventory->GetMaxBackpackAccessDistance();
		bKeepOpen = FVector::Dist(MyPawn->GetActorLocation(), Backpack->GetActorLocation()) <= MaxDistance;
	}

	if (!bKeepOpen)
	{
		CloseTeammateBackpack();
	}
}

void USOHUDWidget::RefreshInventory()
{
	bAmmoReserveDirty = true; // 탄창 패널의 예비 수를 다음 갱신 때 다시 센다

	USOInventoryComponent* Inventory = PlayerInventory.Get();
	ASOBackpack* Backpack = Inventory ? Inventory->GetEquippedBackpack() : nullptr;
	USOInventoryComponent* NewBackpackInventory = IsValid(Backpack) ? Backpack->GetInventoryComponent() : nullptr;

	if (BackpackInventory.Get() != NewBackpackInventory)
	{
		if (USOInventoryComponent* Previous = BackpackInventory.Get())
		{
			Previous->OnInventorySlotsChanged.RemoveDynamic(
				this,
				&USOHUDWidget::RefreshInventory
			);
		}

		BackpackInventory = NewBackpackInventory;

		if (NewBackpackInventory)
		{
			NewBackpackInventory->OnInventorySlotsChanged.AddUniqueDynamic(
				this,
				&USOHUDWidget::RefreshInventory
			);
		}
	}

	// 배낭을 벗거나 잃으면 패널도 닫힌다
	if (!IsValid(Backpack) && bBackpackOpen)
	{
		bBackpackOpen = false;
		if (ASOPlayerController* PC = Cast<ASOPlayerController>(GetOwningPlayer()))
		{
			// 커서·입력 모드도 되돌린다
			PC->ApplyGameInputMode();
		}
	}

	// 배낭 슬롯은 Tab으로 열었을 때만 보인다 (배낭 안 아이템은 바로 선택 불가)
	const bool bShowBackpack = IsValid(Backpack) && bBackpackOpen;
	if (BackpackPanelClass)
	{
		// 배낭 전용 패널을 쓰면 HUD 안의 예전 배낭 슬롯은 숨긴다
		SetBackpackVisible(false);

		if (bViewingTeammateBackpack)
		{
			// E로 연 팀원 배낭. 팀원 배낭 내용이 바뀌면 패널이 직접 다시 그린다 (SetInventory에서 바인딩)
			const APawn* Teammate = TeammatePawn.Get();
			const APlayerState* TeammatePS = Teammate ? Teammate->GetPlayerState() : nullptr;
			UpdateBackpackPanel(TeammateBackpackInventory.Get(), true, TeammateBackpackTitleText,
				TeammatePS ? FText::FromString(TeammatePS->GetPlayerName()) : FText::GetEmpty());
		}
		else
		{
			const APlayerState* PS = GetOwningPlayerState();
			UpdateBackpackPanel(NewBackpackInventory, bShowBackpack, BackpackTitleText,
				PS ? FText::FromString(PS->GetPlayerName()) : FText::GetEmpty());
		}
	}
	else
	{
		SetBackpackVisible(bShowBackpack);
	}
	RefreshSlot(Inventory, false, 2);
	RefreshSlot(NewBackpackInventory, true, 4);
}

void USOHUDWidget::RefreshSlot(USOInventoryComponent* Inventory, bool bBackpack, int32 SlotCount)
{
	// 인벤토리가 바뀌면 손 슬롯 바를 잠깐 보인다
	if (const UWorld* World = GetWorld())
	{
		HandBarActiveTime = World->GetTimeSeconds();
	}

	for (int32 Index = 0; Index < SlotCount; ++Index)
	{
		// 슬롯 위젯이 SOItemSlotWidget이면 드래그로 옮길 수 있게 인벤토리·칸 번호를 알려 준다
		if (USOItemSlotWidget* SlotWidget = Cast<USOItemSlotWidget>(FindSlotWidget(this, bBackpack, Index)))
		{
			SlotWidget->SetSlotSource(Inventory, Index);
			AllowClicksToReachSlot(SlotWidget, this);
		}

		const FInventorySlot* InventorySlot = Inventory ? Inventory->GetSlot(Index) : nullptr;
		if (!InventorySlot || InventorySlot->IsEmpty())
		{
			SetSlot(bBackpack, Index, NAME_None, nullptr, 0);
			SetSlotInfo(bBackpack, Index, FText::GetEmpty(), -1.f);
			ApplySlotInfoToWidget(FindSlotWidget(this, bBackpack, Index), FText::GetEmpty(), -1.f);
			continue;
		}

		const FSOItemData* Data = Inventory->FindItemData(InventorySlot->ItemID);

		// DT_Item에 아이콘이 없으면 대체 아이콘을 보내서 슬롯이 빈 칸처럼 보이지 않게 한다
		UTexture2D* Icon = Data ? Data->Icon.Get() : nullptr;
		if (!Icon)
		{
			Icon = FallbackItemIcon;
		}
		SetSlot(bBackpack, Index, InventorySlot->ItemID, Icon, InventorySlot->Quantity);

		// 이름(없으면 행 이름)과 남은 양 비율
		const FText DisplayName = (Data && !Data->DisplayName.IsEmpty())
			? Data->DisplayName : FText::FromName(InventorySlot->ItemID);
		const float RemainingFraction = (Data && Data->bConsumeRemaining && Data->MaxRemainingAmount > 0)
			? FMath::Clamp(static_cast<float>(InventorySlot->RemainingAmount) / Data->MaxRemainingAmount, 0.f, 1.f)
			: -1.f;
		SetSlotInfo(bBackpack, Index, DisplayName, RemainingFraction);
		ApplySlotInfoToWidget(FindSlotWidget(this, bBackpack, Index), DisplayName, RemainingFraction);
	}
}

void USOHUDWidget::UnbindInventory()
{
	if (USOInventoryComponent* Inventory = PlayerInventory.Get())
	{
		Inventory->OnInventorySlotsChanged.RemoveDynamic(
			this,
			&USOHUDWidget::RefreshInventory
		);
	}

	if (USOInventoryComponent* Inventory = BackpackInventory.Get())
	{
		Inventory->OnInventorySlotsChanged.RemoveDynamic(
			this,
			&USOHUDWidget::RefreshInventory
		);
	}

	PlayerInventory.Reset();
	BackpackInventory.Reset();
}

void USOHUDWidget::UpdateBackpackPanel(USOInventoryComponent* BackpackInv, bool bShow, const FText& Title, const FText& OwnerName)
{
	if (!BackpackPanel)
	{
		if (!bShow)
		{
			return;
		}
		BackpackPanel = CreateWidget<USOBackpackPanelWidget>(GetOwningPlayer(), BackpackPanelClass);
		if (!BackpackPanel)
		{
			return;
		}
		BackpackPanel->AddToViewport(BackpackPanelZOrder);
		// 패널 크기 (ScaleBox로 레이아웃을 키워서 선명하게)
		BackpackPanel->SetPanelScale(BackpackPanelScale);
	}

	BackpackPanel->SetInventory(BackpackInv, Title, OwnerName);
	BackpackPanel->SetPanelOpen(bShow);
}
