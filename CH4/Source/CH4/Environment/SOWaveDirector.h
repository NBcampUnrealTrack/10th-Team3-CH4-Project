#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "SOWaveDirector.generated.h"

class APawn;
class ASOWaterRise;
class UBoxComponent;
class UNiagaraComponent;
class UNiagaraSystem;
struct FSOLevelBalanceRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FWaveWarningSignature, int32, WaveIndex, double, HitServerTime, float, RemainingTime, float, CrestZ);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FWaveSignature, int32, WaveIndex, float, CrestZ);

// 일정 간격 파도. 바다에서 박스 Forward 방향으로 밀려오며 지나가는 곳을 밂
// 경고·도착 시각은 박스 바다 쪽 끝 기준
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

	// 박스 바다 쪽 끝 가운데
	FVector GetWaveOrigin() const;
	FVector GetWaveDirection() const;

	// 박스 바다 쪽 끝에서 진행 방향으로 잰 거리 (cm)
	float GetWaveDistance(const FVector& Location) const;

	UPROPERTY(BlueprintAssignable, Category = "Environment")
	FWaveWarningSignature OnWaveWarning;

	UPROPERTY(BlueprintAssignable, Category = "Environment")
	FWaveSignature OnWaveHit;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<UBoxComponent> Area;

	UPROPERTY(EditAnywhere, Category = "Environment", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<ASOWaterRise> WaterRise;

	// 파도 마루를 따라가는 물보라. 보는 사람 근처 구간만
	UPROPERTY(EditAnywhere, Category = "Effects")
	TObjectPtr<UNiagaraSystem> CrestEffect;

	// 파도가 벽에 부딪힐 때 물보라
	UPROPERTY(EditAnywhere, Category = "Effects")
	TObjectPtr<UNiagaraSystem> ImpactEffect;

	// 마루 물보라 구간 폭 (cm)
	UPROPERTY(EditAnywhere, Category = "Effects", meta = (ClampMin = "0"))
	float CrestEffectWidth = 12000.f;

	// 벽 찾는 간격 (cm)
	UPROPERTY(EditAnywhere, Category = "Effects", meta = (ClampMin = "100"))
	float ImpactLaneSpacing = 500.f;

	// 이 거리 밖 충돌은 안 보여줌 (cm)
	UPROPERTY(EditAnywhere, Category = "Effects", meta = (ClampMin = "0"))
	float ImpactEffectDistance = 15000.f;

private:
	struct FWaveImpact
	{
		FVector Location;
		FVector Normal;
		float Time = 0.f;
		float Height = 0.f;
	};

	void ResetWaves();
	void PushPassedPawns(float MatchTime, const FSOLevelBalanceRow& BalanceRow);
	void PushPassedBodies(float MatchTime, const FSOLevelBalanceRow& BalanceRow);
	bool IsInArea(const FVector& Location) const;
	float GetWaterZAtTime(float Time) const;
	int32 GetPassingWave(float MatchTime, const FSOLevelBalanceRow& BalanceRow) const;

	void UpdateEffects(float MatchTime, const FSOLevelBalanceRow& BalanceRow);
	void FindImpacts(int32 WaveIndex, const FSOLevelBalanceRow& BalanceRow);
	bool GetViewLocation(FVector& OutLocation) const;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> CrestComponent;

	TMap<TWeakObjectPtr<APawn>, int32> PushedWaves;
	TArray<FWaveImpact> Impacts;

	int32 WarnedWave = 0;
	int32 HitWave = 0;
	int32 BodyWave = 0;
	int32 ImpactWave = 0;
	float BodyFrontDistance = 0.f;
	float NextHitTime = 0.f;
	double MatchStartTime = -1.0;
};
