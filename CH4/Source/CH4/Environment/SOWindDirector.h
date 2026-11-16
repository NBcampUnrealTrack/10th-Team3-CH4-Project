#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "SOWindDirector.generated.h"

class ASOWaterRise;
class UBoxComponent;
struct FSOLevelBalanceRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FGustWarningSignature, int32, GustIndex, double, StartServerTime, float, RemainingTime);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FGustSignature, int32, GustIndex);

// 높이별 기본 바람 + 돌풍. 박스 Forward 방향이 바람 방향
UCLASS()
class CH4_API ASOWindDirector : public AActor
{
	GENERATED_BODY()

public:
	ASOWindDirector();

	virtual void Tick(float DeltaSeconds) override;
	virtual void Reset() override;

	// 해당 높이의 배율. 구간 밖이면 0
	UFUNCTION(BlueprintPure, Category = "Environment")
	float GetWindScale(float Height) const;

	// 바람 쪽이 막혀 있으면 true
	UFUNCTION(BlueprintPure, Category = "Environment")
	bool IsSheltered(const FVector& Location, const AActor* IgnoredActor) const;

	// Used by character movement prediction and saved-move replay, independently of director Tick.
	FVector GetCharacterWindVelocityAtTime(const APawn* Pawn, float MatchTime, float MoveDuration = 0.f) const;
	static float GetGustFraction(float MatchTime, float MoveDuration, float Interval, float Duration);

	UFUNCTION(BlueprintPure, Category = "Environment")
	bool IsGustActive() const { return StartedGust > EndedGust; }

	UFUNCTION(BlueprintPure, Category = "Environment")
	bool IsWarningActive() const;

	UPROPERTY(BlueprintAssignable, Category = "Environment")
	FGustWarningSignature OnGustWarning;

	UPROPERTY(BlueprintAssignable, Category = "Environment")
	FGustSignature OnGustStarted;

	UPROPERTY(BlueprintAssignable, Category = "Environment")
	FGustSignature OnGustEnded;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<UBoxComponent> Area;

	UPROPERTY(EditAnywhere, Category = "Environment", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	// 수면 아래는 바람 안 받음
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<ASOWaterRise> WaterRise;

	// 힘 적용 간격 (초)
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0.02"))
	float ApplyInterval = 0.1f;

private:
	void ResetGusts();
	void EndGust();
	void ApplyWind(float DeltaSeconds, const FSOLevelBalanceRow& BalanceRow);

	int32 WarnedGust = 0;
	int32 StartedGust = 0;
	int32 EndedGust = 0;
	float NextGustTime = 0.f;
	float ApplyTimer = 0.f;
	double MatchStartTime = -1.0;
};
