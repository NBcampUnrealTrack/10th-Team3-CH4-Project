// ============================================================================
// SOPauseMenuWidget.h
//
// [역할]
//   일시정지 메뉴의 C++ 베이스. 계속하기 / 세션 나가기 / 게임 종료, 호스트·클라이언트 표시.
//
// [연결된 곳]
//   - ASOPlayerController          : 메뉴를 열고(NotifyOpened) 닫는다(ClosePauseMenu)
//   - UNetworkTestSessionSubsystem : 세션 나가기(LeaveSession), 게임 종료(QuitGame)
//   - WBP_PauseMenu                : 레이아웃. Btn_Resume / Btn_Leave / Btn_Quit / Txt_Role 이름이면 자동 연결
//
// [네트워크]
//   리슨 서버 호스트가 나가면 세션이 끝나 모든 클라이언트가 함께 끊긴다 (IsHost로 구분).
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOPauseMenuWidget.generated.h"

class UButton;
class UTextBlock;

/**
 * 일시정지 메뉴 베이스. WBP에서 아래 이름의 위젯을 두면 자동 연결됨 (모두 선택 사항).
 *  - Btn_Resume : 계속하기
 *  - Btn_Leave  : 세션 나가기 (호스트면 세션 종료)
 *  - Btn_Quit   : 게임 종료
 *  - Txt_Role   : "호스트" / "클라이언트" 표시
 * 버튼 없이 BP에서 Resume / LeaveSession / QuitGame을 직접 호출해도 됨.
 */
UCLASS(Abstract, Blueprintable)
class CH4_API USOPauseMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 컨트롤러가 메뉴를 띄운 직후 호출
	void NotifyOpened();

	UFUNCTION(BlueprintCallable, Category = "SO|PauseMenu")
	void Resume();

	UFUNCTION(BlueprintCallable, Category = "SO|PauseMenu")
	void LeaveSession();

	UFUNCTION(BlueprintCallable, Category = "SO|PauseMenu")
	void QuitGame();

	// 리슨 서버 호스트면 true. 나가면 모든 클라이언트가 함께 끊김
	UFUNCTION(BlueprintPure, Category = "SO|PauseMenu")
	bool IsHost() const;

protected:
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	// 메뉴가 열릴 때마다 호출. 호스트 여부에 따라 나가기 문구 등을 바꿀 때 사용
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|PauseMenu")
	void OnMenuOpened(bool bIsHost);

	UPROPERTY(EditDefaultsOnly, Category = "SO|PauseMenu")
	FText HostRoleText = NSLOCTEXT("SOPauseMenu", "HostRole", "호스트");

	UPROPERTY(EditDefaultsOnly, Category = "SO|PauseMenu")
	FText ClientRoleText = NSLOCTEXT("SOPauseMenu", "ClientRole", "클라이언트");

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|PauseMenu")
	TObjectPtr<UButton> Btn_Resume;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|PauseMenu")
	TObjectPtr<UButton> Btn_Leave;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|PauseMenu")
	TObjectPtr<UButton> Btn_Quit;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|PauseMenu")
	TObjectPtr<UTextBlock> Txt_Role;

private:
	UFUNCTION()
	void HandleResumeClicked();

	UFUNCTION()
	void HandleLeaveClicked();

	UFUNCTION()
	void HandleQuitClicked();
};
