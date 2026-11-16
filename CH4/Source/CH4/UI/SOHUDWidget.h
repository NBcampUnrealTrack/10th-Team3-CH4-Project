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
//       * 슬롯 위젯(WBP_SOItemSlot)의 TXT_Name, PB_Remaining은 C++가 이름으로 찾아 직접 채운다
//         (BaseSlot_0~1 = 기본 슬롯, BaseSlot_3~6 = 배낭 슬롯)
//
// [네트워크]
//   로컬 플레이어 화면 전용. 서버에서 복제된 값만 읽는다.
//
// [에디터에서 조절]
//   WBP_SOHUD > Class Defaults > SO|HUD (안내 문구, 대체 아이콘 FallbackItemIcon)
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

	// 키 안내는 SOPlayerCharacter의 입력 배치(E 상호작용, 좌클릭 받치기, 휠 거리, 우클릭 기울이기·Q/E 돌리기)와 맞춰야 한다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText CarryPromptText = NSLOCTEXT("SOHUD", "CarryPrompt3", "E 놓기 · 좌클릭 길게 받치기 · 휠 거리 · 우클릭+마우스 기울이기 · 우클릭+Q/E 돌리기");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText JoinPromptText = NSLOCTEXT("SOHUD", "JoinPrompt", "접합 중... E를 계속 누르세요");

	// 지지 중일 때 프롬프트. 비워 두면 표시하지 않는다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText SupportPromptText = NSLOCTEXT("SOHUD", "SupportPrompt2", "받치는 중 (스태미나 소모) · 좌클릭을 떼면 다시 들기 · E 손 놓기");

	// 위에 사람이 서 있어 판자를 들 수 없을 때 잠깐 보여 주는 안내
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText RiderBlockedPromptText = NSLOCTEXT("SOHUD", "RiderBlockedPrompt", "위에 사람이 있어 판자를 들 수 없어요");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt", meta = (ClampMin = "0.0"))
	float RiderBlockedShowTime = 2.f;

	// 본드건 장착 중 (분사 전)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondEquippedPromptText = NSLOCTEXT("SOHUD", "BondEquippedPrompt3", "좌클릭 길게: 판자와 벽이 맞닿은 곳에 폼 뿌리기");

	// 본드건 탄창이 비었을 때
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondEmptyPromptText = NSLOCTEXT("SOHUD", "BondEmptyPrompt2", "본드가 비었어요 · 본드를 손에 들고 좌클릭해 충전");

	// 본드 아이템을 손에 들었을 때 (뒤에 본드건 탄창 잔량이 붙는다)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondRefillPromptText = NSLOCTEXT("SOHUD", "BondRefillPrompt", "좌클릭: 본드건 충전");

	// 네일건을 들었을 때 (뒤에 못 잔량이 붙는다)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText NailEquippedPromptText = NSLOCTEXT("SOHUD", "NailEquippedPrompt2", "좌클릭: 판자를 맞혀 뒤쪽 벽에 못 박기");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText NailEmptyPromptText = NSLOCTEXT("SOHUD", "NailEmptyPrompt2", "못이 비었어요 · 못을 손에 들고 좌클릭해 충전");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText NailRefillPromptText = NSLOCTEXT("SOHUD", "NailRefillPrompt", "좌클릭: 네일건 충전");

	// ── 해체 (E 길게) ──
	// 고정된 판자를 조준했을 때. {0} = 짧아지며 해체할 수 있는 남은 횟수
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText DismantleAimPromptText = NSLOCTEXT("SOHUD", "DismantleAimPrompt", "E 길게: 해체 (판자가 짧아짐 · 남은 횟수 {0})");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText DismantleAimBreakPromptText = NSLOCTEXT("SOHUD", "DismantleAimBreakPrompt", "E 길게: 해체 (이 판자는 부서져요)");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText DismantlingPromptText = NSLOCTEXT("SOHUD", "DismantlingPrompt", "해체 중... E를 계속 누르세요");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText DismantleBreakingPromptText = NSLOCTEXT("SOHUD", "DismantleBreakingPrompt", "해체 중... 판자가 부서집니다");

	// 해체 중 문구 뒤에 붙는다. {0} = 해체 중 문구, {1} = 같이 떨어질 판자 수
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText DismantleCollapsePromptFmt = NSLOCTEXT("SOHUD", "DismantleCollapsePrompt", "{0} · 연결된 판자 {1}개도 떨어져요");

	// 못을 쏜 뒤 결과(고정됨·실패 이유)를 보여 주는 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt", meta = (ClampMin = "0.0"))
	float NailResultShowTime = 1.5f;

	// 본드를 뿌리는데 접합할 이음새가 아닐 때
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondNoTargetPromptText = NSLOCTEXT("SOHUD", "BondNoTargetPrompt2", "판자와 벽이 맞닿은 곳을 조준하세요");

	// 이음새에 본드를 뿌리는 중
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondSprayingPromptText = NSLOCTEXT("SOHUD", "BondSprayingPrompt", "본드 뿌리는 중...");

	// 지지 중 판자에서 너무 멀어졌을 때 프롬프트 (SupportPromptText 대신 표시)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText SupportReachWarningPromptText = NSLOCTEXT("SOHUD", "SupportReachWarningPrompt", "판자에서 너무 멀어요! 가까이 가세요");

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
	// 비어 있으면 슬롯이 빈 칸처럼 보여서, 기본값으로 엔진 기본 텍스처를 넣어 둔다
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
	TObjectPtr<UTextBlock> PromptChipText;

	// 조준점에서 아래로 떨어진 거리와 글자 크기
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
	FString LastPrompt;
	bool bHasPrompt = false;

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

	static FText GetNailShotResultText(ESONailShotResult Result);

	TWeakObjectPtr<class USONailGunComponent> NailGun;
};
