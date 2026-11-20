// ============================================================================
// SOPlayerController.h
//
// [역할]
//   로컬 플레이어의 UI를 만들고 연결한다. 인게임 HUD 생성, 일시정지 메뉴 열기/닫기, 일시정지 키 입력.
//
// [연결된 곳]
//   - USOHUDWidget          : BeginPlay/ReceivedPlayer에서 생성, 폰이 바뀔 때(SetPawn) BindPawn 호출
//   - USOPauseMenuWidget    : TogglePauseMenu / OpenPauseMenu / ClosePauseMenu
//   - USOResultWidget       : 경기 단계가 ClearResult / FailResult 면 띄우고, 다시 도전은 ServerRequestRetry 로 보낸다
//   - ASOSpectateCamera     : 경기 중 내가 죽어 있으면 살아 있는 팀원을 3인칭으로 본다 (마우스로 궤도, 클릭으로 다음 사람)
//   - USOSpectateWidget     : 관전 중 화면 아래 안내 (누구를 보고 있는지)
//   - BP_SOPlayerController : HUDWidgetClass, PauseMenuClass, UIMappingContext(IMC_UI), PauseAction(IA_Pause) 지정
//   - NetworkTestPlayerController : 이 클래스를 상속하므로 같은 UI 동작을 물려받음
//
// [네트워크]
//   - 위젯은 IsLocalController()일 때만 만든다. 리슨 서버 호스트가 다른 플레이어 몫을 만들지 않는다.
//   - 일시정지 메뉴는 게임 시간을 멈추지 않고, 이 플레이어의 폰 입력만 막는다.
//
// [에디터에서 조절]
//   BP_SOPlayerController > Class Defaults > SO|UI
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Components/SlateWrapperTypes.h"
#include "GameFramework/PlayerController.h"
#include "SOPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class USOHUDWidget;
class USOPauseMenuWidget;
class USOResultWidget;

/**
 * 로컬 플레이어 UI(HUD, 일시정지 메뉴) 생성과 연결 담당.
 * 리슨 서버에서 서버 쪽 원격 클라이언트 컨트롤러는 위젯을 만들지 않음.
 */
UCLASS()
class CH4_API ASOPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "SO|UI")
	USOHUDWidget* GetHUDWidget() const { return HUDWidget; }

	UFUNCTION(BlueprintPure, Category = "SO|UI")
	bool IsPauseMenuOpen() const;

	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void TogglePauseMenu();

	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void OpenPauseMenu();

	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void ClosePauseMenu();

	// Tab: 내 배낭 패널 (배낭 슬롯은 이걸 열었을 때만 보이고 다룰 수 있다)
	UFUNCTION(BlueprintPure, Category = "SO|UI")
	bool IsBackpackPanelOpen() const;

	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void ToggleBackpackPanel();

	// 배낭 패널이 열려 있으면 게임+UI(커서 보임), 아니면 게임 전용으로 입력 모드를 맞춘다
	void ApplyGameInputMode();

	// E: 팀원 배낭이 열려 있으면 닫고, 아니면 바라보는 방향 가까이 있는 팀원의 배낭을 연다.
	// 무언가 처리했으면 true (캐릭터는 이후 E 동작을 하지 않는다)
	bool TryToggleTeammateBackpack();

	// 팀원 배낭을 열 때 그 팀원이 화면 중앙에서 이 각도(도) 안에 있어야 한다
	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	float TeammateBackpackAimAngle = 35.f;

	virtual void SetPawn(APawn* InPawn) override;
	virtual void ReceivedPlayer() override;

	// 서버(USOCinematicSubsystem)가 인원이 모이면 부른다: 이 화면에서 인트로 시네마틱 재생
	UFUNCTION(Client, Reliable)
	void ClientPlayIntro();

	// 경기 결과 화면(클리어·실패)이 떠 있는지
	UFUNCTION(BlueprintPure, Category = "SO|UI")
	bool IsResultScreenOpen() const;

	// 결과 화면의 [다시 도전]: 서버에 재도전 요청 (실패 단계에서만 받아들여진다)
	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void RequestRetry();

	ASOPlayerController();

	// 죽은 뒤 살아 있는 팀원을 3인칭으로 보고 있는지
	UFUNCTION(BlueprintPure, Category = "SO|UI")
	bool IsSpectating() const { return bSpectating; }

	virtual void PlayerTick(float DeltaTime) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	TSubclassOf<USOHUDWidget> HUDWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	TSubclassOf<USOPauseMenuWidget> PauseMenuClass;

	// 일시정지 토글 입력. 캐릭터 IMC와 별개로 컨트롤러가 추가함
	UPROPERTY(EditDefaultsOnly, Category = "SO|UI|Input")
	TObjectPtr<UInputMappingContext> UIMappingContext;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI|Input")
	TObjectPtr<UInputAction> PauseAction;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI|Input")
	int32 UIMappingPriority = 1;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	int32 HUDZOrder = 0;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	int32 PauseMenuZOrder = 100;

	// 경기 결과 화면. 기본값은 C++ 기본 레이아웃 (WBP 로 바꿔 끼울 수 있다)
	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	TSubclassOf<USOResultWidget> ResultScreenClass;

	// 일시정지 메뉴보다 아래 (결과 화면에서도 Esc 메뉴를 열 수 있게)
	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	int32 ResultScreenZOrder = 90;

	// ── 관전 (죽은 뒤) ──
	// 시점 돌리기·다음 사람 입력. 캐릭터와 같은 액션의 값을 읽기만 한다 (바인딩하지 않아 살아 있을 때 입력을 가로채지 않는다)
	UPROPERTY(EditDefaultsOnly, Category = "SO|Spectate")
	TObjectPtr<UInputAction> SpectateLookAction;

	UPROPERTY(EditDefaultsOnly, Category = "SO|Spectate")
	TObjectPtr<UInputAction> SpectateNextAction;

	UPROPERTY(EditDefaultsOnly, Category = "SO|Spectate")
	TSubclassOf<class USOSpectateWidget> SpectateWidgetClass;

	// HUD 위에 겹치는 경기 안내 (판자 튜토리얼·수위계·대기 알림)
	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	TSubclassOf<class USOMatchGuideWidget> MatchGuideWidgetClass;

	// 팀원 발밑에서 이만큼 위를 중심으로 돈다 (cm)
	UPROPERTY(EditDefaultsOnly, Category = "SO|Spectate")
	float SpectatePivotHeight = 130.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|Spectate")
	float SpectateArmLength = 380.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|Spectate")
	float SpectateMinPitch = -70.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|Spectate")
	float SpectateMaxPitch = 45.f;

private:
	void UpdateSpectate(float DeltaTime);
	void StartSpectate();
	void StopSpectate(bool bRestorePawnInput);
	// 살아 있는 팀원 중 다음 사람 (Step: +1 다음, 0 지금 사람이 없을 때만 고르기)
	void PickSpectateTarget(int32 Step);
	void GetSpectateCandidates(TArray<APawn*>& Out) const;

	bool bSpectating = false;
	bool bSpectateNextHeld = false;
	ESlateVisibility SavedHUDVisibility = ESlateVisibility::SelfHitTestInvisible;
	FRotator SpectateRotation = FRotator::ZeroRotator;
	TWeakObjectPtr<APawn> SpectateTarget;

	UPROPERTY(Transient)
	TObjectPtr<class ASOSpectateCamera> SpectateCamera;

	UPROPERTY(Transient)
	TObjectPtr<class USOSpectateWidget> SpectateWidget;

	void EnsureLocalUI();
	void AddUIMappingContext();
	void HandlePauseInput();
	void HandleDebugReviveInput();

	// Z: 개발/테스트 빌드에서 살아 있는 팀원 위치로 탈락한 팀원 소생.
	UFUNCTION(Server, Reliable)
	void ServerDebugReviveTeammates(int32 MatchId);

	// 경기 단계를 보고 결과 화면을 띄우거나 닫는다 (로컬 컨트롤러에서 0.2초마다)
	void UpdateResultScreen();

	UFUNCTION(Server, Reliable)
	void ServerRequestRetry(int32 MatchId);

	// 결과 화면 그래프용: 경기 중 1초마다 모든 플레이어의 높이를 기록 (각 화면에서 따로)
	void RecordHeights(const class ASOGameState* State);

	UPROPERTY(Transient)
	TObjectPtr<USOResultWidget> ResultScreen;

	FTimerHandle ResultCheckTimer;

	struct FHeightTrack
	{
		float StartZ = 0.f;
		float MaxRise = 0.f;
		// (경기 시간 초, 시작 높이 기준 cm)
		TArray<FVector2f> Points;
	};
	// 입장 순서를 지키려고 배열로 둔다
	TArray<TPair<TWeakObjectPtr<APlayerState>, FHeightTrack>> HeightTracks;
	int32 TrackedMatchId = INDEX_NONE;
	float NextHeightSampleTime = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<USOHUDWidget> HUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<class USOMatchGuideWidget> MatchGuideWidget;

	UPROPERTY(Transient)
	TObjectPtr<USOPauseMenuWidget> PauseMenu;
};
