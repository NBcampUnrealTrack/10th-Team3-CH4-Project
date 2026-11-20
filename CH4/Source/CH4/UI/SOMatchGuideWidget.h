// ============================================================================
// SOMatchGuideWidget.h
//
// [역할]
//   HUD 위에 겹쳐 그리는 경기 안내.
//   - 왼쪽: 판자 붙이기 튜토리얼. 들기 → 거리·기울이기 → 받쳐 주기 → 붙이기. 해낸 단계는 체크된다.
//     다 해내면 잠깐 "다 익혔어요"를 띄우고 사라진다. 한 번 익히면 같은 접속 안에서는 다시 안 뜬다.
//   - 오른쪽: 수위계. 내 발에서 물까지 거리와 1분에 오르는 높이. 물이 다가올수록 막대가 차오른다.
//   - 위 가운데: 팀원 기다리는 중(1/2), 물이 더 빨리 차오름, 팀원이 나감 알림.
//
// [연결된 곳]
//   - ASOPlayerController 가 HUD 와 같이 만든다. HUD 가 숨으면(시네마틱·관전) 같이 숨는다.
//   - USOMaterialInteractionComponent (들기·받치기), ASOPlayerCharacter (손 슬롯·회전 키), ASOMaterial (접합 상태)
//   - ASOWaterRise (수위), ASOGameState (단계·경기 시간·참가자)
//
// [네트워크]
//   로컬 화면 전용. 복제된 값만 읽는다.
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOMatchGuideWidget.generated.h"

class UBorder;
class UProgressBar;
class UTextBlock;
class UVerticalBox;
class ASOWaterRise;
class ASOMaterial;

UCLASS(Blueprintable)
class CH4_API USOMatchGuideWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 튜토리얼 단계 (화면 순서)
	enum class EStep : uint8 { Carry, Adjust, Support, Join, Count };

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// 수위계 막대가 가득 차는 거리 (cm). 물이 이 거리 안으로 들어오면 막대가 오르기 시작한다
	UPROPERTY(EditDefaultsOnly, Category = "SO|Guide", meta = (ClampMin = "100"))
	float WaterGaugeRange = 1000.f;

	// 이 거리(cm)보다 가까우면 수위계를 빨갛게
	UPROPERTY(EditDefaultsOnly, Category = "SO|Guide", meta = (ClampMin = "0"))
	float WaterDangerDistance = 250.f;

	// 위 가운데 알림이 떠 있는 시간 (초)
	UPROPERTY(EditDefaultsOnly, Category = "SO|Guide", meta = (ClampMin = "0.5"))
	float NoticeTime = 3.5f;

private:
	void BuildLayout();
	void UpdateTutorial(float DeltaTime);
	void UpdateWaterGauge(float DeltaTime);
	void UpdateBanner(float DeltaTime);
	void CompleteStep(EStep Step);
	void ShowNotice(const FText& Text, bool bAlert);
	bool DetectNewJoint();

	UPROPERTY(Transient) TObjectPtr<UBorder> TutorialCard;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> StepDots;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> StepTexts;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TutorialFooter;

	UPROPERTY(Transient) TObjectPtr<UBorder> WaterCard;
	UPROPERTY(Transient) TObjectPtr<UProgressBar> WaterBar;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WaterDistanceText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WaterRateText;

	UPROPERTY(Transient) TObjectPtr<UBorder> BannerPill;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> BannerText;

	TWeakObjectPtr<ASOWaterRise> WaterRise;
	float NextWaterSearchTime = 0.f;
	float LastRiseRate = -1.f;      // cm/분
	float DisplayedWaterFill = 0.f; // 막대가 부드럽게 따라가게

	TArray<bool> StepDone;
	bool bTutorialFinished = false;
	float TutorialOutroTime = -1.f; // 다 익힌 뒤 지난 시간 (사라지는 연출)
	float JointScanTimer = 0.f;
	TSet<TWeakObjectPtr<ASOMaterial>> KnownJoined;
	bool bJointBaselineTaken = false;

	FText NoticeMessage;
	bool bNoticeAlert = false;
	float NoticeRemaining = 0.f;
	TArray<FString> LastPlayerNames;
	bool bPlayersTracked = false;
};
