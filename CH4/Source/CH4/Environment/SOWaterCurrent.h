#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "SOWaterCurrent.generated.h"

class ASOWaterRise;
class UBoxComponent;
struct FCollisionQueryParams;
struct FSOLevelBalanceRow;

// 물살 영역. 박스 Forward 방향으로 흐름
UCLASS()
class CH4_API ASOWaterCurrent : public AActor
{
	GENERATED_BODY()

public:
	ASOWaterCurrent();

	virtual void Tick(float DeltaSeconds) override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<UBoxComponent> Area;

	UPROPERTY(EditAnywhere, Category = "Environment", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<ASOWaterRise> WaterRise;

	// 힘 적용 간격 (초)
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0.02"))
	float ApplyInterval = 0.1f;

private:
	void ApplyCurrent(float DeltaSeconds, const FSOLevelBalanceRow& BalanceRow);

	// 막힌 곳 반영한 물살 방향. 길이 1 = 물살 속도
	FVector GetFlow(const FVector& Location, float Radius, const FCollisionQueryParams& QueryParams, const FSOLevelBalanceRow& BalanceRow) const;

	float ApplyTimer = 0.f;
};
