// ============================================================================
// SOResultWidget.h
//
// [역할]
//   경기 결과 화면 (탐사 보고서 카드). 위에 비스듬한 리본 배너(탈출 성공 / 탈출 실패),
//   왼쪽 스프링 노트 구멍, 플레이 시간, 플레이어별 오른 높이(m), 시간에 따른 높이 그래프.
//   실패면 [다시 도전] [나가기], 클리어면 [나가기].
//
// [연결된 곳]
//   - ASOPlayerController : 경기 중 1초마다 모두의 높이를 기록해 두었다가, 경기 단계가 ClearResult / FailResult 가 되면
//                           ShowResult 로 넘기고 띄운다. 다른 단계가 되면 닫는다.
//                           다시 도전은 컨트롤러가 서버로 보낸다(RequestRetry → ASOGameMode::RetryMatch)
//   - UNetworkTestSessionSubsystem : 나가기(LeaveSession)
//   - WBP 로 꾸밀 때 : Txt_Title / Txt_Subtitle / Txt_Time / Box_Heights / Btn_Retry / Btn_Leave 이름이면 자동 연결.
//                      WBP 가 비어 있으면 C++ 가 기본 레이아웃을 만든다
//
// [네트워크]
//   다시 도전은 누구든 누를 수 있고, 먼저 도착한 요청 하나만 서버가 받아들인다 (RetryMatch 가 단계와 경기 번호를 확인).
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOResultWidget.generated.h"

class UButton;
class UHorizontalBox;
class UTextBlock;

// 결과 화면에 그릴 플레이어 한 명의 기록
struct FSOResultLine
{
	FText Name;
	FLinearColor Color = FLinearColor::White;
	// 시작 높이보다 가장 높이 올라간 만큼 (cm)
	float MaxRise = 0.f;
	// (경기 시간 초, 시작 높이 기준 높이 cm)
	TArray<FVector2f> Points;
};

// 시간(가로) x 오른 높이(세로) 꺾은선 그래프. 플레이어마다 한 줄
UCLASS()
class CH4_API USOHeightGraphWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetLines(const TArray<FSOResultLine>& InLines, float InMaxTime, float InMaxRise);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TArray<FSOResultLine> Lines;
	float MaxTime = 1.f;
	float MaxRise = 1.f;
};

UCLASS(Blueprintable)
class CH4_API USOResultWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 내용 채우기. 열려 있는 동안 늦게 도착한 기록을 반영하려고 여러 번 불러도 된다.
	// bCleared: 탈출 성공이면 true. Seconds: 플레이 시간. Lines: 플레이어별 높이 기록
	void ShowResult(bool bCleared, float Seconds, const TArray<FSOResultLine>& Lines);

	// 화면에 띄운 직후 한 번: 재도전 버튼 초기화와 열림 연출
	void NotifyOpened();

	// 재도전 요청을 보냈으면 버튼을 잠그고 안내 문구로 바꾼다
	void SetRetryPending();

	UFUNCTION(BlueprintCallable, Category = "SO|Result")
	void Retry();

	UFUNCTION(BlueprintCallable, Category = "SO|Result")
	void LeaveSession();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|Result")
	TObjectPtr<UTextBlock> Txt_Title;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|Result")
	TObjectPtr<UTextBlock> Txt_Subtitle;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|Result")
	TObjectPtr<UTextBlock> Txt_Time;

	// 플레이어별 오른 높이 칸이 들어갈 자리
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|Result")
	TObjectPtr<UHorizontalBox> Box_Heights;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|Result")
	TObjectPtr<UButton> Btn_Retry;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "SO|Result")
	TObjectPtr<UButton> Btn_Leave;

	// 결과가 정해질 때마다 호출 (WBP 에서 연출을 붙일 때)
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|Result")
	void OnResultShown(bool bCleared);

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Text")
	FText ClearTitle = NSLOCTEXT("SOResult", "ClearTitle", "탈출 성공");

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Text")
	FText ClearSubtitle = NSLOCTEXT("SOResult", "ClearSubtitle", "신호탄을 쏘아 구조됐어요");

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Text")
	FText FailTitle = NSLOCTEXT("SOResult", "FailTitle", "탈출 실패");

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Text")
	FText FailSubtitle = NSLOCTEXT("SOResult", "FailSubtitle", "모두 쓰러졌어요");

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Text")
	FText RetryText = NSLOCTEXT("SOResult", "Retry", "다시 도전");

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Text")
	FText RetryPendingText = NSLOCTEXT("SOResult", "RetryPending", "다시 시작하는 중…");

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Text")
	FText LeaveText = NSLOCTEXT("SOResult", "Leave", "나가기");

	// 열릴 때 페이드·확대 시간(초)과 시작 크기
	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Layout", meta = (ClampMin = "0.0"))
	float OpenFadeTime = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|Result|Layout", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float OpenStartScale = 0.9f;

private:
	void BuildDefaultLayout();
	UButton* MakeButton(UHorizontalBox* Parent, const FText& Label, bool bPrimary, UTextBlock*& OutLabel);
	void RebuildHeightBoxes(const TArray<FSOResultLine>& Lines);

	UFUNCTION()
	void HandleRetryClicked();

	UFUNCTION()
	void HandleLeaveClicked();

	// 기본 레이아웃을 만들었을 때만 채워진다
	UPROPERTY(Transient)
	TObjectPtr<UWidget> PanelRoot;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> RetryRow;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> RetryLabel;

	// 배너 바탕 (성공·실패 색)
	UPROPERTY(Transient)
	TObjectPtr<class UBorder> BannerBorder;

	UPROPERTY(Transient)
	TObjectPtr<USOHeightGraphWidget> Graph;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Txt_GraphMax;

	float OpenElapsed = -1.f;
	bool bRetryPending = false;
	bool bShownCleared = false;
	// 플레이어별 높이 칸의 이름·값 글자. 사람 수가 바뀔 때만 칸을 다시 만든다
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> HeightNames;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> HeightValues;
};
