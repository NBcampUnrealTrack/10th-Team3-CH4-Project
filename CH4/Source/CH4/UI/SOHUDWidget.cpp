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

namespace
{
	constexpr float DirectorSearchInterval = 1.f;
	constexpr float StaminaEpsilon = 0.05f;
	constexpr float JoinProgressEpsilon = 0.01f;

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

		if (UTextBlock* NameText = Cast<UTextBlock>(SlotWidget->GetWidgetFromName(TEXT("TXT_Name"))))
		{
			NameText->SetText(DisplayName);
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
}

void USOHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ResetCachedState();

	// 아이콘 없는 아이템용 대체 아이콘. BP에서 지정하지 않았으면 엔진 기본 텍스처를 쓴다
	if (!FallbackItemIcon)
	{
		FallbackItemIcon = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	}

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

	// 스태미나 바 (자동 숨김 대상)
	for (const TCHAR* Name : { TEXT("PB_Stamina"), TEXT("PB_StaminaMax") })
	{
		if (UWidget* Bar = GetWidgetFromName(Name))
		{
			StaminaWidgets.Add(Bar);
		}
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
	const bool bShowQuickbar = (PC && PC->IsBackpackPanelOpen()) || Now - HandBarActiveTime < HandBarShowTime;
	QuickbarAlpha = FMath::Lerp(QuickbarAlpha, bShowQuickbar ? 1.f : 0.f, Step);
	if (UWidget* Quickbar = QuickbarRoot.Get())
	{
		Quickbar->SetRenderOpacity(QuickbarAlpha);
	}

	// 스태미나: 가득 차 있고 한동안 변화가 없으면 숨긴다
	const bool bStaminaFull = LastStaminaEffectiveMax > 0.f && LastStaminaCurrent >= LastStaminaEffectiveMax - 0.5f;
	const bool bShowStamina = !bStaminaFull || Now - StaminaActiveTime < StaminaShowTime;
	StaminaAlpha = FMath::Lerp(StaminaAlpha, bShowStamina ? 1.f : 0.f, Step);
	for (const TWeakObjectPtr<UWidget>& Bar : StaminaWidgets)
	{
		if (UWidget* Widget = Bar.Get())
		{
			Widget->SetRenderOpacity(StaminaAlpha);
		}
	}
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

	const FLinearColor Paper(FColor(0xF3, 0xE9, 0xD2));
	const FLinearColor Ink(FColor(0x3B, 0x2A, 0x1E));

	// 크림 종이 + 갈색 마커 테두리 (모서리를 조금씩 다르게 해서 손그림 느낌)
	FSlateBrush Brush;
	Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
	Brush.TintColor = FSlateColor(Paper);
	Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(10.f, 13.f, 9.f, 12.f), FSlateColor(Ink), 2.5f);
	Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;

	PromptChip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PromptChip"));
	PromptChip->SetBrush(Brush);
	PromptChip->SetPadding(FMargin(14.f, 6.f, 14.f, 7.f));
	PromptChip->SetVisibility(ESlateVisibility::Collapsed); // 기울이면 글자가 흐려져서 반듯하게 둔다

	PromptChipText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PromptChipText"));
	FSlateFontInfo Font = PromptChipText->GetFont();
	if (const UTextBlock* OldPrompt = Cast<UTextBlock>(GetWidgetFromName(TEXT("TXT_Prompt"))))
	{
		Font = OldPrompt->GetFont(); // 한글이 나오는 기존 글꼴을 그대로 쓴다
	}
	Font.Size = PromptChipFontSize;
	Font.OutlineSettings = FFontOutlineSettings();
	PromptChipText->SetFont(Font);
	PromptChipText->SetColorAndOpacity(FSlateColor(Ink));
	PromptChipText->SetShadowColorAndOpacity(FLinearColor::Transparent);
	PromptChipText->SetJustification(ETextJustify::Center);
	PromptChip->SetContent(PromptChipText);

	if (UCanvasPanelSlot* ChipSlot = Root->AddChildToCanvas(PromptChip))
	{
		ChipSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		ChipSlot->SetAlignment(FVector2D(0.5f, 0.f));
		ChipSlot->SetPosition(FVector2D(0.f, PromptChipOffsetY));
		ChipSlot->SetAutoSize(true);
		ChipSlot->SetZOrder(20);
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
	switch (Reason)
	{
	case EJoinRejectReason::NoTarget:     return NSLOCTEXT("SOHUD", "JoinNoTarget", "근처에 지지 중인 판자가 없습니다");
	case EJoinRejectReason::Busy:         return NSLOCTEXT("SOHUD", "JoinBusy", "지금은 접합할 수 없습니다");
	case EJoinRejectReason::NotSupported: return NSLOCTEXT("SOHUD", "JoinNotSupported", "판자를 먼저 받쳐 주세요");
	case EJoinRejectReason::InvalidItem:  return NSLOCTEXT("SOHUD", "JoinInvalidItem", "접합에 쓸 재료가 없습니다");
	case EJoinRejectReason::NotEnough:    return NSLOCTEXT("SOHUD", "JoinNotEnough", "재료가 부족합니다");
	case EJoinRejectReason::NoSurface:    return NSLOCTEXT("SOHUD", "JoinNoSurface", "판자 끝에 붙일 면이 없습니다");
	case EJoinRejectReason::SlotBusy:     return NSLOCTEXT("SOHUD", "JoinSlotBusy", "다른 작업 중인 슬롯입니다");
	case EJoinRejectReason::TooEarly:     return NSLOCTEXT("SOHUD", "JoinTooEarly", "조금 더 누르고 있어야 합니다");
	case EJoinRejectReason::Interrupted:  return NSLOCTEXT("SOHUD", "JoinInterrupted", "작업이 중단되었습니다");
	case EJoinRejectReason::HasRider:     return NSLOCTEXT("SOHUD", "DismantleHasRider2", "이 판자나 연결된 판자 위에 사람이 있어 해체할 수 없습니다");
	default:                              return FText::GetEmpty();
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

	if (bHasHazardState && bWave == bLastWaveWarning && bGust == bLastGustWarning)
	{
		return;
	}

	bHasHazardState = true;
	bLastWaveWarning = bWave;
	bLastGustWarning = bGust;
	SetHazardWarnings(bWave, bGust);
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

	FText Prompt = FText::GetEmpty();
	const UWorld* PromptWorld = GetWorld();
	const bool bRiderBlockedRecent = PromptWorld && PromptWorld->GetTimeSeconds() - LastRiderBlockedTime <= RiderBlockedShowTime;
	if (Interaction)
	{
		if (bRiderBlockedRecent)
		{
			Prompt = RiderBlockedPromptText;
		}
		else if (bLegacyJoining)
		{
			Prompt = JoinPromptText;
		}
		else if (bDismantling)
		{
			Prompt = Interaction->IsDismantleBreaking() ? DismantleBreakingPromptText : DismantlingPromptText;

			// 이 판자에 매달린 판자도 같이 떨어지면 알려 준다
			if (const int32 CollapseCount = Interaction->GetDismantleCollapseCount(); CollapseCount > 0)
			{
				Prompt = FText::Format(DismantleCollapsePromptFmt, Prompt, FText::AsNumber(CollapseCount));
			}
		}
		else if (Interaction->GetCarriedMaterial())
		{
			// 손그림 조작 힌트가 보이면 문장 안내는 생략한다
			Prompt = ActiveHint != EControlHint::None ? FText::GetEmpty() : CarryPromptText;
		}
		else if (Gun && Gun->IsEquipped())
		{
			FText Base;
			if (Gun->GetMagazine() <= 0)
			{
				Base = BondEmptyPromptText;
			}
			else if (!Gun->IsSpraying())
			{
				Base = BondEquippedPromptText;
			}
			else
			{
				Base = Gun->HasSprayTarget() ? BondSprayingPromptText : BondNoTargetPromptText;
			}
			// 탄창 잔량은 손 슬롯 바(2번 칸 잔량 바)가 보여 준다
			Prompt = Base;
		}
		else if (Nail && Nail->IsEquipped())
		{
			FText Base = Nail->GetMagazine() <= 0 ? NailEmptyPromptText : NailEquippedPromptText;

			// 방금 쏜 결과를 잠깐 보여 준다 (실패 이유 안내)
			const UWorld* World = GetWorld();
			const bool bRecentShot = World && World->GetTimeSeconds() - Nail->GetLastShotTime() <= NailResultShowTime;
			const FText ResultText = bRecentShot ? GetNailShotResultText(Nail->GetLastShotResult()) : FText::GetEmpty();
			if (!ResultText.IsEmpty())
			{
				Base = ResultText;
			}

			Prompt = Base; // 잔량은 3번 칸 잔량 바
		}
		else if (const FSOItemData* HeldItem = GetHeldItemData())
		{
			// 손에 본드·못 아이템을 들었으면 충전 안내
			if (Gun && HeldItem->bIsJointItem && HeldItem->bConsumeRemaining)
			{
				Prompt = BondRefillPromptText;
			}
			else if (Nail && USONailGunComponent::IsNailItem(HeldItem))
			{
				Prompt = NailRefillPromptText;
			}
		}
		else if (Interaction->IsSupporting())
		{
			Prompt = Interaction->IsSupportReachWarningActive() ? SupportReachWarningPromptText
				: (ActiveHint != EControlHint::None ? FText::GetEmpty() : SupportPromptText);
		}

		// 아무 안내도 없을 때 고정된 판자를 조준하고 있으면 해체 안내 (남은 해체 횟수 또는 부서짐)
		if (Prompt.IsEmpty())
		{
			if (const ASOMaterial* Target = Interaction->FindDismantleTarget())
			{
				Prompt = Target->WillBreakOnDismantle()
					? DismantleAimBreakPromptText
					: FText::Format(DismantleAimPromptText,
						FText::AsNumber(Target->GetMaxShortenCount() - Target->GetDismantleCount()));
			}
		}
	}

	const FString PromptString = Prompt.ToString();
	if (bHasPrompt && PromptString == LastPrompt)
	{
		return;
	}

	bHasPrompt = true;
	LastPrompt = PromptString;

	// 종이 칩이 있으면 그걸 쓰고, 예전 알약(TXT_Prompt)은 비워서 숨긴다
	if (PromptChip && PromptChipText)
	{
		PromptChipText->SetText(Prompt);
		PromptChip->SetVisibility(Prompt.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
		SetInteractionPrompt(FText::GetEmpty());
	}
	else
	{
		SetInteractionPrompt(Prompt);
	}
}

void USOHUDWidget::BindMaterialInteraction(APawn* Pawn)
{
	BondGun = IsValid(Pawn) ? Pawn->FindComponentByClass<USOBondGunComponent>() : nullptr;
	NailGun = IsValid(Pawn) ? Pawn->FindComponentByClass<USONailGunComponent>() : nullptr;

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
	OnSupportBlockedByRider();
}

void USOHUDWidget::NativeOnJoinRejected(EJoinRejectReason Reason)
{
	OnJoinRejectedNotice(Reason, GetJoinRejectText(Reason));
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

FText USOHUDWidget::GetNailShotResultText(ESONailShotResult Result)
{
	switch (Result)
	{
	case ESONailShotResult::Nailed:     return NSLOCTEXT("SOHUD", "NailNailed", "고정됨!");
	case ESONailShotResult::NoPlank:    return NSLOCTEXT("SOHUD", "NailNoPlank", "판자를 맞혀야 해요");
	case ESONailShotResult::PlankFixed: return NSLOCTEXT("SOHUD", "NailPlankFixed", "더 고정할 수 없는 판자예요");
	case ESONailShotResult::NoSurface:  return NSLOCTEXT("SOHUD", "NailNoSurface", "판자 바로 뒤에 벽·바닥이 없어요");
	case ESONailShotResult::BadSurface: return NSLOCTEXT("SOHUD", "NailBadSurface", "뒤에 있는 것에는 박을 수 없어요");
	default:                            return FText::GetEmpty();
	}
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
