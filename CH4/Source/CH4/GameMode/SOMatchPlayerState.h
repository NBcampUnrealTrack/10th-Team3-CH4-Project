#pragma once

#include "CoreMinimal.h"
#include "Player/State/SOPlayerState.h"
#include "SOMatchPlayerState.generated.h"

// 결과 화면용 생존·구조 기록
UCLASS()
class CH4_API ASOMatchPlayerState : public ASOPlayerState
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Match")
	bool IsDead() const { return bIsDead; }

	UFUNCTION(BlueprintPure, Category = "Match")
	int32 GetRescueCount() const { return RescueCount; }

	void SetDead(bool bDead);
	void AddRescue();

	virtual void Reset() override;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Match")
	bool bIsDead = false;

	UPROPERTY(VisibleInstanceOnly, Category = "Match")
	int32 RescueCount = 0;
};
