#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "SOWaveDirector.generated.h"

class ASOWaterRise;
class UBoxComponent;
struct FSOLevelBalanceRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FWaveWarningSignature, int32, WaveIndex, double, HitServerTime, float, RemainingTime, float, CrestZ);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FWaveSignature, int32, WaveIndex, float, CrestZ);

// 일정 간격 파도. 박스 Forward 방향으로 밂
UCLASS()
class CH4_API ASOWaveDirector : public AActor
{
	GENERATED_BODY()

public:
	ASOWaveDirector();

	virtual void Tick(float DeltaSeconds) override;
	virtual void Reset() override;

	UFUNCTION(BlueprintPure, Category = "Environment")
	bool IsWarningActive() const;

	// 판자를 날려 보내는 거리 (밸런스 HazardPlankPlayerRange, 콘솔 so.Hazard.PlankRange 우선). 0 이하 = 제한 없음
	float GetPlankPlayerRange() const;

	UPROPERTY(BlueprintAssignable, Category = "Environment")
	FWaveWarningSignature OnWaveWarning;

	UPROPERTY(BlueprintAssignable, Category = "Environment")
	FWaveSignature OnWaveHit;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<UBoxComponent> Area;

	UPROPERTY(EditAnywhere, Category = "Environment", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<ASOWaterRise> WaterRise;

private:
	void ResetWaves();
	void ApplyWave(int32 WaveIndex, float CrestZ, const FSOLevelBalanceRow& BalanceRow);
	bool IsInArea(const FVector& Location) const;
	float GetWaterZAtTime(float Time) const;

	int32 WarnedWave = 0;
	int32 HitWave = 0;
	float NextHitTime = 0.f;
	double MatchStartTime = -1.0;
};
