#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "SOWaterCurrent.generated.h"

class APawn;
class ASOWaterRise;
class UBoxComponent;
class UPrimitiveComponent;
class UWaterBodyComponent;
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
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<UBoxComponent> Area;

	UPROPERTY(EditAnywhere, Category = "Environment", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Environment")
	TObjectPtr<ASOWaterRise> WaterRise;

	// 힘 적용 간격 (초)
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0.02"))
	float ApplyInterval = 0.1f;

	// 영역 안 물체 다시 찾는 간격 (초). 영역이 커서 자주 찾으면 무거움
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0.1"))
	float BodyScanInterval = 1.f;

	// 물에 뜬 물체가 물살 속도로 맞춰지는 비율 (1/s)
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0"))
	float WaterDrag = 1.5f;

	// 물에 뜬 물체 출렁임 감쇠비
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0"))
	float BuoyancyDampingRatio = 0.5f;

	// 물속 회전 감쇠 (1/s)
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "0"))
	float WaterAngularDamping = 1.f;

	// 이 시간 동안 걸려 있는 잔해는 상류로 (초)
	UPROPERTY(EditAnywhere, Category = "Environment", meta = (ClampMin = "1"))
	float DebrisStuckTime = 20.f;

private:
	struct FDriftBody
	{
		TWeakObjectPtr<UPrimitiveComponent> Component;
		FVector Flow = FVector::ZeroVector;
		float WaterDepth = 0.f;
		float StuckTime = 0.f;
		bool bDebris = false;
	};

	void PushPawns(const TArray<APawn*>& Pawns, float DeltaSeconds, float WaterZ, const FCollisionQueryParams& QueryParams, const FSOLevelBalanceRow& BalanceRow);

	// 물에 닿은 물체 모으고 흐름 갱신
	void UpdateDriftBodies(float DeltaSeconds, float WaterZ, FCollisionQueryParams& QueryParams, const FSOLevelBalanceRow& BalanceRow);

	// 수면 높이에 파도 더함
	float GetSurfaceZ(const FVector& Location, float WaterZ, float WaterDepth) const;

	// 매 틱 부력과 물살
	void ApplyDrift(float DeltaSeconds, float WaterZ, const FSOLevelBalanceRow& BalanceRow) const;

	// 막힌 곳 반영한 물살 방향. 길이 1 = 물살 속도
	FVector GetFlow(const FVector& Location, float Radius, const FCollisionQueryParams& QueryParams, const FSOLevelBalanceRow& BalanceRow) const;

	// 화면 파도 높이 계산용
	UPROPERTY(Transient)
	TObjectPtr<UWaterBodyComponent> OceanBody;

	TArray<FDriftBody> DriftBodies;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> AreaBodies;

	float ApplyTimer = 0.f;
	float BodyScanTimer = 0.f;

	// 이번 틱 판 시간
	float WaveTime = 0.f;
};
