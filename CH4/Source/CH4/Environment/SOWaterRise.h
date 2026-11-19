#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "SOWaterRise.generated.h"

class AWaterBodyOcean;
class ASOWaveDirector;
class UMaterialParameterCollection;
struct FSOLevelBalanceRow;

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

	// 파도 구역 바다 쪽 끝의 파도 포함 수면
	UFUNCTION(BlueprintPure, Category = "Environment")
	float GetWaterZWithWave() const;

	// Pure historical query for predicted/replayed character movement.
	float GetWaterZWithWaveAtTime(float Time) const;

	// 해당 위치의 파도 포함 수면
	UFUNCTION(BlueprintPure, Category = "Environment")
	float GetWaterZWithWaveAt(const FVector& Location) const;

	float GetWaterZWithWaveAtLocationTime(const FVector& Location, float Time) const;

	// 해당 위치의 파도 높이 (cm)
	float GetSurgeHeightAt(const FVector& Location, float Time) const;

	// 파도 마루가 해당 위치에 닿는 시각과 파도 구역에 닿는 시각의 차이 (초)
	float GetWaveDelay(const FVector& Location) const;

	// 해당 위치의 파도 높이 비율. 먼바다에서 작음
	float GetWaveScale(const FVector& Location) const;

	FVector GetWaveDirection() const;

	// 파도 마루의 진행 거리. 파도 구역 바다 쪽 끝 기준 (cm)
	float GetWaveFrontDistance(int32 WaveIndex, float Time) const;

	// 일정 간격마다 속도가 늘 때 누적 상승량
	UFUNCTION(BlueprintPure, Category = "Environment")
	static float CalcRiseHeight(float Time, float StartSpeed, float SpeedStep, float StepInterval);

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, Category = "Environment", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	// 바다 머티리얼에 파도 값 전달
	UPROPERTY(EditAnywhere, Category = "Environment")
	TObjectPtr<UMaterialParameterCollection> WaveCollection;

	// 바다에 반영할 최소 변화량 (cm). 반영할 때마다 물 영역을 다시 계산해서 너무 작으면 안 됨
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0.1"))
	float FloodUpdateStep = 3.f;

	// 바다에 반영하는 간격 (초). 0이면 매 프레임. 길면 파도가 계단처럼 차오름
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0"))
	float FloodUpdateInterval = 0.f;

private:
	float GetRiseHeightAtTime(float Time) const;
	float GetSurgeHeightAtTime(float Time) const;
	float GetWaveDistance(const FVector& Location) const;
	float GetMatchTime() const;
	float GetOceanBaseZ() const;
	void SetFloodHeight(float Height);
	void UpdateWaveCollection(float Time);

	static float CalcWaveDelay(float Distance, const FSOLevelBalanceRow& BalanceRow);
	static float CalcWaveScale(float Distance, const FSOLevelBalanceRow& BalanceRow);

	UPROPERTY(Transient)
	TObjectPtr<AWaterBodyOcean> Ocean;

	UPROPERTY(Transient)
	TObjectPtr<ASOWaveDirector> WaveDirector;

	// 시작 때 바다 높이
	float OceanBaseZ = 0.f;
	float FloodHeight = 0.f;
	float LastWaveTime = 0.f;
};
