#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "SOWaterRise.generated.h"

// 판 시간 기준으로 수위 계산해서 바다 높이에 반영
UCLASS()
class CH4_API ASOWaterRise : public AActor
{
	GENERATED_BODY()

public:
	ASOWaterRise();

	virtual void Tick(float DeltaSeconds) override;
	virtual void Reset() override;

	// 판 시작 후 오른 높이 (cm)
	UFUNCTION(BlueprintPure, Category = "Environment")
	float GetRiseHeight() const;

	// 파도 제외 수면
	UFUNCTION(BlueprintPure, Category = "Environment")
	float GetWaterZ() const;

	// 해당 시간의 수면 높이 (파도 제외)
	UFUNCTION(BlueprintPure, Category = "Environment")
	float GetWaterZAtTime(float Time) const;

	// 파도 포함 현재 수면
	UFUNCTION(BlueprintPure, Category = "Environment")
	float GetWaterZWithWave() const;

	// Pure historical query for predicted/replayed character movement.
	float GetWaterZWithWaveAtTime(float Time) const;

	// 일정 간격마다 속도가 늘 때 누적 상승량
	UFUNCTION(BlueprintPure, Category = "Environment")
	static float CalcRiseHeight(float Time, float StartSpeed, float SpeedStep, float StepInterval);

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, Category = "Environment", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	// 바다에 반영할 최소 변화량 (cm). 반영할 때마다 물 영역을 다시 계산해서 너무 작으면 안 됨
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0.1"))
	float FloodUpdateStep = 3.f;

	// 바다에 반영하는 최소 간격 (초). 파도 때 매 프레임 다시 계산하면 끊김
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0"))
	float FloodUpdateInterval = 0.1f;

private:
	float GetRiseHeightAtTime(float Time) const;
	float GetSurgeHeightAtTime(float Time) const;
	float GetMatchTime() const;
	float GetOceanBaseZ() const;
	void SetFloodHeight(float Height);

	float FloodHeight = 0.f;
	float FloodUpdateTimer = 0.f;
};
