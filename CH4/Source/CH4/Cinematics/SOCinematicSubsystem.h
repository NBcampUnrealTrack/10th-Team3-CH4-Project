// ============================================================================
// SOCinematicSubsystem.h
//
// [역할]
//   경기 단계에 맞춰 시네마틱을 재생하는 월드 서브시스템. 맵에 따로 놓을 것이 없다.
//
//   인트로 (LS_Intro)
//   - 서버: 대기 단계에서 필요한 인원(DT_LevelBalance RequiredPlayerCount)이 모이면
//     모든 컨트롤러에 ClientPlayIntro 를 보내고, 시퀀스 길이만큼 지나면 StartMatch 를 부른다.
//     (경기 시간·파도·돌풍 시간표는 인트로가 끝난 뒤부터 흐른다)
//   - 같은 월드에서 두 번째 판부터(재도전)는 인트로 없이 바로 StartMatch
//   - 각 화면: 재생 중 HUD 숨김·입력 막음, 경기가 시작되면(캐릭터 스폰) 정리
//
//   탈출 (LS_Escape)
//   - ClearCinematic(옥상 조명탄으로 클리어) 이 되면 모든 화면에서 재생
//     (HUD 숨김, 입력 막음, 실제 플레이어 캐릭터 숨김 - 시퀀스의 인부 둘이 플레이어 역할)
//   - 서버는 시퀀스 길이만큼 지나면 ASOGameMode::EndCinematic 을 불러 결과 단계로 넘긴다
//   - 마지막 프레임(암전)에서 멈춰 있다가 다음 판(대기/진행)이 되면 정리한다
//
// [조건]
//   GameState 가 ASOGameState 인 월드에서만 동작 (메인 메뉴 등은 무시)
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Components/SlateWrapperTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "SOCinematicSubsystem.generated.h"

class ALevelSequenceActor;
class ULevelSequence;
class ULevelSequencePlayer;

UENUM()
enum class ESOCinematic : uint8
{
	None,
	Intro,
	Escape
};

UCLASS()
class CH4_API USOCinematicSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// ASOPlayerController::ClientPlayIntro 에서 부른다 (이 화면에서만 재생)
	void PlayIntroLocal();

	ESOCinematic GetPlaying() const { return Playing; }

private:
	void TickServerIntro();
	void Play(ESOCinematic Kind);
	void Stop();
	void SetLocalPresentationHidden(bool bHidden, bool bHidePawns);

	UPROPERTY(Transient)
	TObjectPtr<ULevelSequencePlayer> SequencePlayer;

	UPROPERTY(Transient)
	TObjectPtr<ALevelSequenceActor> SequenceActor;

	ESOCinematic Playing = ESOCinematic::None;

	// 숨겼다가 되돌릴 캐릭터
	TArray<TWeakObjectPtr<AActor>> HiddenPawns;

	// 숨기기 전 HUD 표시 상태 (로컬 플레이어 HUD)
	ESlateVisibility SavedHUDVisibility = ESlateVisibility::SelfHitTestInvisible;
	bool bHUDHidden = false;

	int32 EscapeMatchId = INDEX_NONE;

	// 서버: 이 월드 시간이 되면 EndCinematic
	double EndCinematicTime = -1.0;

	// 서버: 인트로 진행 (끝나는 월드 시간). 음수면 진행 중 아님
	double IntroEndTime = -1.0;
	bool bIntroDone = false;
};
