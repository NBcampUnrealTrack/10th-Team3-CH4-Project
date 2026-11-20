#pragma once

#include "CoreMinimal.h"
#include "Player/State/SOPlayerState.h"
#include "SOMatchPlayerState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPlayerMatchDataSignature);

// 결과 화면용 생존·구조 기록
UCLASS()
class CH4_API ASOMatchPlayerState : public ASOPlayerState
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(BlueprintAssignable, Category = "Match")
	FPlayerMatchDataSignature OnPlayerMatchDataChanged;
	UFUNCTION(BlueprintPure, Category = "Match")
	bool IsDead() const { return bIsDead; }

	UFUNCTION(BlueprintPure, Category = "Match")
	int32 GetRescueCount() const { return RescueCount; }

	void SetDead(bool bDead);
	void AddRescue();

	virtual void Reset() override;

protected:
	// 재접속 때 사망·구조 기록 유지
	virtual void CopyProperties(APlayerState* PlayerState) override;
	virtual void OverrideWith(APlayerState* PlayerState) override;

private:
	UFUNCTION()
	void OnRep_PlayerMatchData();
	void NotifyPlayerMatchDataChanged();

	UPROPERTY(VisibleInstanceOnly, ReplicatedUsing = OnRep_PlayerMatchData, Category = "Match")
	bool bIsDead = false;

	UPROPERTY(VisibleInstanceOnly, ReplicatedUsing = OnRep_PlayerMatchData, Category = "Match")
	int32 RescueCount = 0;
};
