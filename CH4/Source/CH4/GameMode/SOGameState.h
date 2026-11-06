#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "GameMode/SOMatchState.h"
#include "SOGameState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMatchPhaseSignature, ESOMatchPhase, NewPhase);

// 판 단계는 엔진 MatchState 사용
UCLASS()
class CH4_API ASOGameState : public AGameState
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Match")
	int32 GetMatchId() const { return MatchId; }

	UFUNCTION(BlueprintPure, Category = "Match")
	ESOMatchPhase GetMatchPhase() const;

	// 판 진행 시간 (초). 판 끝나면 멈춤
	UFUNCTION(BlueprintPure, Category = "Match")
	float GetMatchTime() const;

	UFUNCTION(BlueprintPure, Category = "Match")
	double GetMatchStartTime() const { return MatchStartTime; }

	// 클리어 못 했으면 음수
	UFUNCTION(BlueprintPure, Category = "Match")
	float GetClearTime() const { return ClearTime; }

	UFUNCTION(BlueprintPure, Category = "Match")
	int32 GetAlivePlayerCount() const;

	UPROPERTY(BlueprintAssignable, Category = "Match")
	FMatchPhaseSignature OnMatchPhaseChanged;

	void SetMatchId(int32 NewMatchId);
	void SetMatchStartTime(double Time);
	void SetMatchEndTime(double Time);
	void SetClearTime(float Time);
	void ResetTimes();

	virtual void OnRep_MatchState() override;
	virtual void Reset() override;

private:
	int32 MatchId = 0;
	double MatchStartTime = -1.0;
	double MatchEndTime = -1.0;
	float ClearTime = -1.f;
};
