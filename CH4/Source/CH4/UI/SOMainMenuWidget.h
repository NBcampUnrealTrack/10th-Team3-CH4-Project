// ============================================================================
// SOMainMenuWidget.h
//
// [역할]
//   메인 메뉴 화면. 방 만들기 / 방 찾기(목록에서 참가) / 게임 종료 / 세션 정리.
//   UI만 담당하고, 실제 Steam 세션 처리는 팀원의 UNetworkTestSessionSubsystem을 그대로 호출한다.
//
// [연결된 곳]
//   - ASOMainMenuPlayerController  : 메뉴 레벨에서 이 위젯을 띄운다
//   - UNetworkTestSessionSubsystem : HostSessionOnMap(L_StickOnCity) / FindSessions / JoinSession / LeaveSession / QuitGame,
//                                    상태 문구(Status)·진행 중(bBusy)·OnChanged
//
// [레이아웃]
//   WBP 없이 C++가 만든다 (HUD·일시정지 메뉴와 같은 종이/잉크 팔레트).
//   왼쪽: 타이틀 카드 + 버튼, 오른쪽: 방 목록 카드 (방 찾기를 누른 뒤에만 보임)
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOMainMenuWidget.generated.h"

class UButton;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UWidget;
class UNetworkTestSessionSubsystem;

// 설정 버튼을 눌렀을 때. 설정 화면은 팀원이 만들어 여기에 연결한다 (BP: Bind Event to On Settings Clicked)
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSOMainMenuSettingsClicked);

// 방 목록의 한 줄 (방장 이름 · 인원 · 참가)
UCLASS()
class CH4_API USOMainMenuRoomEntry : public UUserWidget
{
	GENERATED_BODY()

public:
	void Configure(UNetworkTestSessionSubsystem* InSessions, int32 InResultIndex);

protected:
	virtual void NativeOnInitialized() override;

private:
	UFUNCTION()
	void HandleJoinClicked();

	UPROPERTY(Transient)
	TObjectPtr<UNetworkTestSessionSubsystem> Sessions;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CountText;

	int32 ResultIndex = INDEX_NONE;
};

UCLASS(Blueprintable)
class CH4_API USOMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 설정 버튼 클릭. 아직 아무것도 연결되어 있지 않다
	UPROPERTY(BlueprintAssignable, Category = "SO|MainMenu")
	FSOMainMenuSettingsClicked OnSettingsClicked;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu")
	FText TitleText = NSLOCTEXT("SOMainMenu", "Title", "STICK ON");

	// 화면 왼쪽에서 카드까지 거리
	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu")
	float LeftMargin = 96.f;

	// 처음 뜰 때 페이드 + 왼쪽에서 밀려 들어오는 시간
	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu", meta = (ClampMin = "0.0"))
	float IntroTime = 0.45f;

private:
	UFUNCTION()
	void HandleHostClicked();

	UFUNCTION()
	void HandleFindClicked();

	UFUNCTION()
	void HandleQuitClicked();

	UFUNCTION()
	void HandleSettingsClicked();

	UFUNCTION()
	void HandleCleanupClicked();

	// 세션 상태가 바뀔 때마다 (OnChanged) 버튼·상태 문구·방 목록을 다시 그린다
	UFUNCTION()
	void Refresh();

	void BuildLayout();
	UButton* MakeMenuButton(UVerticalBox* Parent, const FText& Label, bool bPrimary);

	UPROPERTY(Transient)
	TObjectPtr<UNetworkTestSessionSubsystem> Sessions;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> MainCard;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> RoomsCard;

	UPROPERTY(Transient)
	TObjectPtr<UButton> HostButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> FindButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> QuitButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> SettingsButton;

	UPROPERTY(Transient)
	TObjectPtr<UButton> CleanupButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RoomsTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RoomsEmptyText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> RoomList;

	// 방 찾기를 눌렀는지 (눌렀을 때만 방 목록 카드를 보인다)
	bool bShowRooms = false;

	// 지금 방 목록에 그려 둔 줄들 (같으면 다시 만들지 않는다)
	TArray<FString> LastRoomLabels;

	float IntroElapsed = 0.f;
	float RoomsIntro = 1.f; // 방 목록 카드가 나타나는 연출 (0 → 1)
};
