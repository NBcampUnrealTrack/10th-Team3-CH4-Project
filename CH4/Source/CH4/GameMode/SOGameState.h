#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "GameMode/SOMatchState.h"
#include "SOGameState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMatchPhaseSignature, ESOMatchPhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMatchDataSignature);

USTRUCT(BlueprintType)
struct FSOMatchReadiness
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 Generation = 0;
	UPROPERTY(BlueprintReadOnly) int32 RequiredPlayers = 2;
	UPROPERTY(BlueprintReadOnly) int32 Players = 0;
	UPROPERTY(BlueprintReadOnly) int32 ReadyPlayers = 0;
};

// 판 단계는 엔진 MatchState 사용
UCLASS()
class CH4_API ASOGameState : public AGameState
{
	GENERATED_BODY()

public:
	const FSOMatchReadiness& GetReadiness() const { return Readiness; }
	void SetReadiness(const FSOMatchReadiness& Value);
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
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

	// 단계와 시간 데이터의 수신 순서와 무관하게 현재 값을 다시 읽는 알림.
	UPROPERTY(BlueprintAssignable, Category = "Match")
	FMatchDataSignature OnMatchDataChanged;

	void SetMatchId(int32 NewMatchId);
	void SetMatchStartTime(double Time);
	void SetMatchEndTime(double Time);
	void SetClearTime(float Time);
	void ResetTimes();

	virtual void OnRep_MatchState() override;
	virtual void Reset() override;

private:
	UPROPERTY(ReplicatedUsing = OnRep_MatchData)
	FSOMatchReadiness Readiness;
	UFUNCTION()
	void OnRep_MatchData();
	void NotifyMatchDataChanged();

	UPROPERTY(ReplicatedUsing = OnRep_MatchData)
	int32 MatchId = 0;
	UPROPERTY(ReplicatedUsing = OnRep_MatchData)
	double MatchStartTime = -1.0;
	UPROPERTY(ReplicatedUsing = OnRep_MatchData)
	double MatchEndTime = -1.0;
	UPROPERTY(ReplicatedUsing = OnRep_MatchData)
	float ClearTime = -1.f;
};
