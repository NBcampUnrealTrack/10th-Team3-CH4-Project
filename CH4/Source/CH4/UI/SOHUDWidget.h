// ============================================================================
// SOHUDWidget.h
//
// [역할]
//   인게임 HUD의 C++ 베이스. C++가 게임 상태를 읽어 BlueprintImplementableEvent로 넘기고,
//   WBP_SOHUD는 받은 값을 화면에 그리기만 한다.
//
// [연결된 곳]
//   - ASOPlayerController   : 이 위젯을 생성하고 BindPawn(내 캐릭터)을 호출
//   - ASOPlayerState        : 스태미나 (ApplyStamina)
//   - ASOWaveDirector / ASOWindDirector : 파도·돌풍 경고 (SetHazardWarnings)
//   - USOMaterialInteractionComponent   : 운반·지지·접합 상태 → 안내 문구, 접합 게이지, 실패 메시지
//   - USOBondGunComponent   : 본드건 분사 게이지·안내 문구
//   - USOInventoryComponent : 슬롯 (SetSlot / SetSlotInfo)
//       * 슬롯 위젯(WBP_SOItemSlot)의 PB_Remaining은 C++가 이름으로 찾아 직접 채운다 (TXT_Name은 숨김)
//         (BaseSlot_0~1 = 기본 슬롯, BaseSlot_3~6 = 배낭 슬롯)
//
// [네트워크]
//   로컬 플레이어 화면 전용. 서버에서 복제된 값만 읽는다.
//
// [에디터에서 조절]
//   WBP_SOHUD > Class Defaults > SO|HUD (안내 아이콘 Icons, 대체 아이콘 FallbackItemIcon)
//   안내는 아이콘 + 짧은 글자 칩(C++가 만듦)으로 보여 주고, 예전 글자 위젯(TXT_Prompt, BD_Toast,
//   BDG_Wave/Gust, VB_SupportHints 등)은 시작할 때 숨긴다
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOMaterial/SOMaterialInteractionComponent.h"
#include "SOHUDWidget.generated.h"

enum class ESONailShotResult : uint8;


class UTexture2D;
class UTextBlock;
class USOInventoryComponent;
class ASOWaveDirector;
class ASOWindDirector;
// 안내 칩에 쓰는 아이콘 묶음. 아이콘 + 짧은 글자로 상황을 알린다
USTRUCT(BlueprintType)
struct FSOHUDIcons
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> MouseLMB;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> BondAim;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> NailShoot;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> ArrowRight;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> BondGun;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> NailGun;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Dismantle;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Break;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Collapse;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> TooFar;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Rider;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Lock;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Check;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Cross;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Wave;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> Wind;
	// 조준점 위에 잠깐 뜨는 성공(초록 ✓)·실패(빨강 ✗) 표시
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> MarkCheck;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> MarkCross;
	// 탄창 패널의 예비 탄약 아이콘 (본드 아이템 / 못 아이템)
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> BondItem;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UTexture2D> NailItem;
};

/**
 * 인게임 HUD 베이스. ASOPlayerController가 로컬 플레이어에게만 생성하고 BindPawn을 호출함.
 * C++이 상태를 읽어 아래 BlueprintImplementableEvent로 넘기므로 WBP는 표시만 구현하면 됨.
 */
UCLASS(Abstract, Blueprintable)
class CH4_API USOHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USOHUDWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "SO|HUD")
	void BindPawn(APawn* Pawn);

	UFUNCTION(BlueprintCallable, Category = "SO|HUD")
	void SetStamina(float Current, float EffectiveMax,float BaseMax);

	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable, Category = "SO|HUD")
	void SetInteractionPrompt(const FText& Prompt);

	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable, Category = "SO|HUD")
	void SetHazardWarnings(bool bWaveActive, bool bGusActive);

	UFUNCTION(BlueprintPure, Category = "SO|HUD")
	static FText GetJoinRejectText(EJoinRejectReason Reason);

	// 못을 쏜 결과의 짧은 글자 (성공이면 빈 글자)
	static FText GetNailShotResultText(ESONailShotResult Result);

	// Tab 배낭 패널. 배낭을 메고 있을 때만 열린다. 배낭 슬롯은 열려 있을 때만 보인다 (SetBackpackVisible)
	UFUNCTION(BlueprintCallable, Category = "SO|HUD")
	void SetBackpackOpen(bool bOpen);

	// 내 배낭이든 팀원 배낭이든 배낭 패널이 열려 있는지 (열려 있으면 커서 표시·시점 고정)
	UFUNCTION(BlueprintPure, Category = "SO|HUD")
	bool IsBackpackOpen() const { return bBackpackOpen || IsViewingTeammateBackpack(); }

	// E: 팀원이 멘 배낭을 같은 패널로 연다. 멀어지거나 팀원이 배낭을 벗으면 자동으로 닫힌다
	void OpenTeammateBackpack(APawn* Teammate);
	void CloseTeammateBackpack();

	UFUNCTION(BlueprintPure, Category = "SO|HUD")
	bool IsViewingTeammateBackpack() const { return bViewingTeammateBackpack; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void ApplyStamina(float CurrentFraction, float MaxFraction);

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void SetBackpackVisible(bool bVisible);

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void SetSlot(bool bBackpack, int32 Index, FName ItemID, UTexture2D* Icon, int32 Quantity);

	// SetSlot과 같은 시점에 호출. 아이콘 외 정보(이름, 남은 양)를 슬롯에 표시할 때 사용 (구현은 선택)
	// RemainingFraction: 남은 양을 쓰는 아이템(본드 등)이면 0~1, 아니면 -1
	// 빈 슬롯이면 DisplayName이 비어 있고 RemainingFraction은 -1
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void SetSlotInfo(bool bBackpack, int32 Index, const FText& DisplayName, float RemainingFraction);

	// 판자 지지 상태. bReachWarning은 지지 중 너무 멀어질 때 true
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnSupportStateUpdated(bool bSupporting, bool bReachWarning);

	// 판자 위에 사람이 있어 지지를 풀 수 없을 때 1회
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnSupportBlockedByRider();

	// 접합 홀드 진행도 (0~1). 접합이 끝나거나 취소되면 bJoining=false
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnJoinProgressUpdated(bool bJoining, float Progress);

	// 접합 실패 1회. Message는 GetJoinRejectText 결과
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnJoinRejectedNotice(EJoinRejectReason Reason, const FText& Message);

	// ── 안내는 아이콘 + 짧은 글자 칩으로 보여 준다 (FSOHUDIcons) ──
	// 위에 사람이 있어 판자를 들거나 해체할 수 없을 때 [사람][자물쇠] 칩을 보여 주는 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt", meta = (ClampMin = "0.0"))
	float RiderBlockedShowTime = 2.f;

	// 못을 쏜 뒤·접합 실패 뒤 조준점 위 ✓/✗ 와 실패 이유를 보여 주는 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt", meta = (ClampMin = "0.0"))
	float NailResultShowTime = 1.5f;

	// 안내 칩에 쓰는 아이콘들 (기본값은 /Game/Stick_On/UI/Icons 의 T_Icon_*)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FSOHUDIcons Icons;

	// 칩 안 아이콘 크기, 조준점 위 ✓/✗ 크기, 파도·돌풍 경고 아이콘 크기
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	float PromptIconSize = 26.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt", meta = (ClampMin = "8.0"))
	float CrosshairMarkSize = 30.f;

	// 해체할 수 있는 판자·이음새를 조준할 때 조준점 크기 (평소 6)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt", meta = (ClampMin = "2.0"))
	float CrosshairTargetSize = 10.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hazard")
	float HazardIconSize = 40.f;

	// 파도·돌풍 경고 칩의 화면 위쪽 가운데로부터 거리
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hazard")
	float HazardOffsetY = 28.f;

	// 돌풍 경고에 돌풍 진행 중 상태도 포함할지
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hazard")
	bool bGustWarningIncludesActiveGust = true;

	// Tab으로 여는 배낭 전용 패널 (WBP_SOBackpackPanel). 비워 두면 예전처럼 HUD 안의 배낭 슬롯(BaseSlot_3~6)을 쓴다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Backpack")
	TSubclassOf<class USOBackpackPanelWidget> BackpackPanelClass;

	// 배낭 패널을 화면에 올릴 순서. HUD(0)보다 위, 일시정지 메뉴(100)보다 아래
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Backpack")
	int32 BackpackPanelZOrder = 10;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Backpack")
	FText BackpackTitleText = NSLOCTEXT("SOHUD", "BackpackTitle", "내 배낭");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Backpack")
	FText TeammateBackpackTitleText = NSLOCTEXT("SOHUD", "TeammateBackpackTitle", "팀원 배낭");

	// 아이템 데이터(DT_Item)에 Icon이 비어 있을 때 슬롯에 대신 보여 줄 아이콘.
	// 비어 있으면 슬롯이 빈 칸처럼 보여서, 기본값으로 T_Icon_ItemUnknown(점선 상자 + 물음표)을 넣어 둔다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Slot")
	TObjectPtr<UTexture2D> FallbackItemIcon;

private:
	UFUNCTION()
	void RefreshInventory();

	void RefreshSlot(USOInventoryComponent* Inventory, bool bBackpack, int32 SlotCount);

	void UnbindInventory();

	void BindMaterialInteraction(APawn* Pawn);
	void UnbindMaterialInteraction();

	UFUNCTION()
	void NativeOnSupportChanged(bool bIsSupporting);

	UFUNCTION()
	void NativeOnSupportReachWarningChanged(bool bWarningActive);

	UFUNCTION()
	void NativeOnSupportBlockedByRider();

	// 마지막으로 "위에 사람이 있어 못 듦" 알림을 받은 시각
	double LastRiderBlockedTime = -1000.0;

	UFUNCTION()
	void NativeOnJoinRejected(EJoinRejectReason Reason);

	void PushSupportState();
	void ResetCachedState();

	void UpdateStamina();
	void UpdateHazards();
	void UpdateJoinAndPrompt();

	// ── 손그림 조작 힌트 (WBP_SOHUD의 HB_CarryHints / HB_RotateHints / HB_SupportHints) ──
	// 판자를 들면 Carry, 우클릭을 누르면 Rotate, 받치는 중이면 Support 그룹을 보이고 "톡" 튀어나오게 한다.
	// 위젯이 없으면 아무것도 하지 않고 예전처럼 안내 문구를 쓴다
	enum class EControlHint : uint8 { None, Carry, Rotate, Support };
	void UpdateControlHints(float DeltaTime);
	UWidget* GetHintGroup(EControlHint Hint) const;

	// ── 손 슬롯 바 (HandSlot_1~3 + BaseSlot_0·1 = 키 1~5) ──
	// 순서를 1~5로 맞추고, 지금 든 칸을 띄워 기울이며 나머지는 흐리게, 본드·못 잔량 바를 채운다
	void SetupHandBar();
	void UpdateHandBar(float DeltaTime);

	TArray<TWeakObjectPtr<UWidget>> HandBarSlots;
	TWeakObjectPtr<class UProgressBar> BondAmmoBar;
	TWeakObjectPtr<class UProgressBar> NailAmmoBar;
	TArray<float> HandSlotBlend;

	// 고른 칸이 위로 뜨는 높이(px), 기울기(도), 고르지 않은 칸 불투명도, 따라가는 빠르기
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|HandBar")
	float HandSlotLift = 7.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|HandBar")
	float HandSlotTilt = -4.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|HandBar", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HandSlotDimOpacity = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|HandBar", meta = (ClampMin = "0.1"))
	float HandSlotAnimSpeed = 14.f;

	// 캔버스 바로 아래 위젯을 ScaleBox로 감싸 선명하게 키운다 (캔버스 위치·앵커는 그대로 옮김). 감싼 ScaleBox를 돌려준다
	class UScaleBox* WrapInScaleBox(UWidget* Target, float Scale);

	// 손 슬롯 바 크기 배율과 화면 가운데 정렬 (스태미나 바와 같은 가운데)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|HandBar", meta = (ClampMin = "0.1"))
	float HandBarScale = 1.2f;

	// ── 입력이 없으면 손 슬롯·스태미나를 숨긴다 ──
	// 손 슬롯: 손 바꾸기·탄창·인벤토리 변화나 배낭 열기 뒤 이 시간(초) 동안 보인다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|AutoHide", meta = (ClampMin = "0.0"))
	float HandBarShowTime = 3.f;

	// 스태미나: 가득 차 있고 이 시간(초) 동안 변화가 없으면 숨긴다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|AutoHide", meta = (ClampMin = "0.0"))
	float StaminaShowTime = 1.5f;

	// 나타나고 사라지는 빠르기
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|AutoHide", meta = (ClampMin = "0.1"))
	float AutoHideFadeSpeed = 6.f;

	void UpdateAutoHide(float DeltaTime);

	TWeakObjectPtr<UWidget> QuickbarRoot;
	TArray<TWeakObjectPtr<UWidget>> StaminaWidgets;
	double HandBarActiveTime = -1000.0;
	double StaminaActiveTime = -1000.0;
	float QuickbarAlpha = 1.f;
	float StaminaAlpha = 1.f;
	int32 LastHandSelected = -1;
	int32 LastBondMagazine = -1;
	int32 LastNailMagazine = -1;

	// ── 진행 링 (조준점 오른쪽 아래 종이 원판 + 주황 링). 본드 고정·해체·접합 진행도를 보여 준다 ──
	// 링이 있으면 예전 진행 바(PB_Join)는 쓰지 않는다
	void CreateProgressRing();
	void SetRingProgress(bool bShow, float Progress);

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Progress")
	TObjectPtr<class UMaterialInterface> ProgressRingMaterial;

	// 조준점에서 원판 왼쪽 위까지의 거리와 원판 지름
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Progress")
	FVector2D ProgressRingOffset = FVector2D(22.f, 10.f);

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Progress", meta = (ClampMin = "8.0"))
	float ProgressRingSize = 40.f;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> ProgressRingRoot;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> ProgressRingMID;

	bool bRingShown = false;

	// ── 안내 문구 종이 칩 (예전 TXT_Prompt 알약 대신 C++가 만든다) ──
	void CreatePromptChip();

	UPROPERTY(Transient)
	TObjectPtr<class UBorder> PromptChip;

	UPROPERTY(Transient)
	TObjectPtr<class UHorizontalBox> PromptChipRow;

	// 칩 한 장의 내용: [E 키캡] [마우스] 아이콘들 + 짧은 글자. bAlert면 빨간 테두리·글자
	struct FPromptSpec
	{
		bool bKeyE = false;
		bool bMouse = false;
		TArray<UTexture2D*, TInlineAllocator<3>> Icons;
		FText Label;
		bool bAlert = false;
		bool IsEmpty() const { return !bKeyE && !bMouse && Icons.Num() == 0 && Label.IsEmpty(); }
		// 지난 프레임과 같은 칩인지 (같으면 다시 그리지 않는다). 문자열을 새로 만들지 않고 값만 비교
		bool SameAs(const FPromptSpec& Other) const
		{
			return bKeyE == Other.bKeyE && bMouse == Other.bMouse && bAlert == Other.bAlert && Icons == Other.Icons
				&& Label.ToString().Equals(Other.Label.ToString(), ESearchCase::CaseSensitive);
		}
	};
	void ApplyPromptSpec(const FPromptSpec& Spec);

	// ── 조준점 바꾸기 (다른 게임들의 히트마커처럼) ──
	// 못 결과·접합 실패: 조준점 자리에 초록 ✓ / 빨강 ✗ 가 톡 떴다 사라진다. 실패 이유는 아래 칩에 짧게
	UPROPERTY(Transient)
	TObjectPtr<class UImage> CrosshairMark;

	TWeakObjectPtr<class UImage> CrosshairDot;
	FLinearColor CrosshairDotColor = FLinearColor::White;
	FVector2D CrosshairDotSize = FVector2D(6.f, 6.f);

	double ResultShownTime = -1000.0;
	double LastSeenNailShotTime = -1.0;
	bool bResultSuccess = false;
	bool bResultMarkShown = false;
	FText ResultReason;
	void ShowResultBadge(bool bSuccess, const FText& Reason);
	void UpdateResultBadge();

	// 조준점 상태: 평소(흰 점) / 대상 조준(주황, 조금 큼) / 잘못 조준(빨강) / 숨김(✓·✗ 표시 중)
	enum class ECrosshairState : uint8 { Normal, Target, Alert, Hidden };
	ECrosshairState CrosshairState = ECrosshairState::Normal;
	bool bCrosshairStateApplied = false;
	void SetCrosshairState(ECrosshairState NewState);

	// 화면 위쪽 가운데 파도·돌풍 경고 칩
	UPROPERTY(Transient)
	TObjectPtr<UWidget> HazardWaveChip;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> HazardWindChip;

	// ── 탄창 패널 (오른쪽 아래, FPS 게임처럼) ──
	// 본드건·네일건을 들면 나타난다: [총 아이콘] 큰 탄창 숫자 / 용량, 아래 [아이템 아이콘] 예비 탄약
	void CreateAmmoPanel();
	void UpdateAmmoPanel(float DeltaTime);

	UPROPERTY(Transient)
	TObjectPtr<UWidget> AmmoPanel;

	UPROPERTY(Transient)
	TObjectPtr<class UImage> AmmoGunIcon;

	UPROPERTY(Transient)
	TObjectPtr<class UImage> AmmoReserveIcon;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AmmoMagText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AmmoCapText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AmmoReserveText;

	float AmmoAlpha = 0.f;
	int32 LastAmmoKind = -1;		// 0 = 본드건, 1 = 네일건
	int32 LastAmmoMag = -1;
	int32 LastAmmoCap = -1;
	int32 LastAmmoReserve = -1;
	float AmmoAppliedAlpha = -1.f;	// 마지막으로 패널에 넣은 투명도 (바뀔 때만 다시 넣는다)
	bool bAmmoReserveDirty = true;	// 인벤토리가 바뀌면 true → 예비 수를 다시 센다
	int32 CachedReserve[2] = { 0, 0 };	// [0] 본드, [1] 못
	float AmmoPunch = 0.f;			// 탄창 숫자가 바뀔 때 톡 튀는 정도

	// 화면 오른쪽 아래 모서리에서 떨어진 거리
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Ammo")
	FVector2D AmmoPanelMargin = FVector2D(32.f, 32.f);

	// 이 비율 이하로 남으면 탄창 숫자를 주황으로
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Ammo", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AmmoLowFraction = 0.25f;

	// 인벤토리(기본 + 배낭)에 있는 예비 탄약: 본드는 남은 양 합계, 못은 개수 합계
	int32 CountReserve(bool bNail) const;

	// 빈 탄창일 때 2·3번 칸 테두리를 빨갛게 깜빡인다
	TWeakObjectPtr<class UBorder> BondSlotBG;
	TWeakObjectPtr<class UBorder> NailSlotBG;
	FSlateBrush BondSlotBrush;
	FSlateBrush NailSlotBrush;
	void UpdateEmptyFlash(class UBorder* Background, const FSlateBrush& Original, bool bFlash, bool& bWasFlashing);
	bool bBondSlotFlashing = false;
	bool bNailSlotFlashing = false;

	// ── 테두리 같이 흐리기 ──
	// 둥근 상자(RoundedBox)의 테두리는 RenderOpacity를 따르지 않아서, 흐려질 때 아이콘보다 늦게 사라진다.
	// 그래서 테두리 색의 알파도 같은 값으로 직접 줄인다 (손 슬롯 바, 스태미나 바, 탄창 패널)
	struct FOutlineFade
	{
		TWeakObjectPtr<UWidget> Widget;
		float BaseAlpha = 1.f;
	};
	struct FOutlineGroup
	{
		TArray<FOutlineFade> Items;
		float AppliedAlpha = 1.f;
	};
	void CollectOutlines(UWidget* Root, FOutlineGroup& Group);
	void ApplyOutlineAlpha(FOutlineGroup& Group, float Alpha);

	FOutlineGroup QuickbarOutlines;
	FOutlineGroup StaminaOutlines;
	FOutlineGroup AmmoOutlines;

	// 조준점에서 아래로 떨어진 거리와 키캡·글자 크기
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	float PromptChipOffsetY = 64.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt", meta = (ClampMin = "6"))
	int32 PromptChipFontSize = 15;

	// 힌트 칩 안 아이콘 크기를 종류별로 통일한다 (마우스 아이콘 / 동작 아이콘)
	void NormalizeHintIcons(UWidget* Group);

	// 동작 아이콘(회전·기울이기·받치기·내려놓기 등)과 마우스 아이콘의 크기 (ScaleBox 배율 적용 전)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hints")
	FVector2D HintActionIconSize = FVector2D(24.f, 24.f);

	// 아이콘 텍스처가 정사각형이라 정사각형으로 둔다 (가로를 좁히면 마우스·화살표가 납작하게 찌그러짐)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hints")
	FVector2D HintMouseIconSize = FVector2D(28.f, 28.f);

	TWeakObjectPtr<UWidget> CarryHints;
	TWeakObjectPtr<UWidget> RotateHints;
	TWeakObjectPtr<UWidget> SupportHints;
	EControlHint ActiveHint = EControlHint::None;
	float HintPopElapsed = 0.f;

	// 힌트가 나타날 때 커졌다 돌아오는 시간(초)과 시작·최대 크기
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hints", meta = (ClampMin = "0.01"))
	float HintPopTime = 0.18f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hints", meta = (ClampMin = "0.0"))
	float HintPopStartScale = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hints", meta = (ClampMin = "1.0"))
	float HintPopPeakScale = 1.08f;

	// 조작 힌트 칩 전체 크기 배율 (위젯에서 정한 크기 × 이 값)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hints", meta = (ClampMin = "0.1"))
	float HintScale = 1.7f;

	// 배낭 패널 크기 배율 (화면 가운데 기준)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Backpack", meta = (ClampMin = "0.1"))
	float BackpackPanelScale = 1.5f;

	TWeakObjectPtr<USOInventoryComponent> PlayerInventory;
	TWeakObjectPtr<USOInventoryComponent> BackpackInventory;
	TWeakObjectPtr<USOMaterialInteractionComponent> MaterialInteraction;
	TWeakObjectPtr<class USOBondGunComponent> BondGun;

	TWeakObjectPtr<ASOWaveDirector> WaveDirector;
	TWeakObjectPtr<ASOWindDirector> WindDirector;
	float DirectorSearchCooldown = 0.f;

	// 값이 바뀔 때만 BP 이벤트 호출
	float LastStaminaCurrent = -1.f;
	float LastStaminaEffectiveMax = -1.f;
	bool bHasHazardState = false;
	bool bLastWaveWarning = false;
	bool bLastGustWarning = false;
	bool bLastJoining = false;
	float LastJoinProgress = -1.f;
	FPromptSpec LastPromptSpec;
	bool bHasPrompt = false;
	float LastBondAmmoPercent = -1.f;
	float LastNailAmmoPercent = -1.f;

	// Tab으로 배낭 패널을 열었는지
	bool bBackpackOpen = false;

	// BackpackPanelClass로 만든 배낭 패널 (처음 필요할 때 생성)
	UPROPERTY(Transient)
	TObjectPtr<class USOBackpackPanelWidget> BackpackPanel;

	void UpdateBackpackPanel(USOInventoryComponent* BackpackInv, bool bShow, const FText& Title, const FText& OwnerName);

	// 팀원 배낭을 열어 두었는지. 약참조가 만료돼도 패널을 닫을 수 있게 따로 둔다
	bool bViewingTeammateBackpack = false;

	// 열어 둔 팀원 배낭과 그 주인
	TWeakObjectPtr<USOInventoryComponent> TeammateBackpackInventory;
	TWeakObjectPtr<APawn> TeammatePawn;

	// 매 틱: 팀원이 멀어지거나 배낭을 벗으면 팀원 배낭 패널을 닫는다
	void UpdateTeammateBackpack();

	// 손(키 4·5)에 든 아이템의 DT_Item 데이터 (본드·못 충전 안내용)
	const struct FSOItemData* GetHeldItemData() const;


	TWeakObjectPtr<class USONailGunComponent> NailGun;
};
