#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "SOLevelBalanceRow.generated.h"

USTRUCT(BlueprintType)
struct FSOWindTier
{
	GENERATED_BODY()

	// 이 높이(Z)부터 적용
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wind")
	float StartHeight = 0.f;

	// 돌풍 배율
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wind")
	float Scale = 1.f;
};

USTRUCT(BlueprintType)
struct FSOLevelBalanceRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Match")
	int32 RequiredPlayerCount = 2;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Match")
	int32 StartingBondCount = 1;

	// cm/s
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water")
	float WaterRiseStartSpeed = 2.f;

	// 단계당 증가량 (cm/s)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water")
	float WaterRiseSpeedStep = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Water")
	float WaterRiseStepInterval = 120.f;

	// 첫 파도에 추가로 기다리는 시간 (초). 첫 도달 시각 = WaveStartDelay + WaveInterval
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave", meta = (ClampMin = "0"))
	float WaveStartDelay = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveInterval = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveWarningTime = 5.f;

	// 수면 기준 파도 높이 (cm)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveHeight = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WavePushDistance = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WavePushDuration = 0.25f;

	// 파도 전에 차오르는 시간 (초)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveSurgeRiseTime = 1.f;

	// 파도 후 빠지는 시간 (초)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveSurgeFallTime = 2.5f;

	// 시가지에서 파도 마루 속도 (cm/s)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveSpeed = 800.f;

	// 먼바다에서 파도 마루 속도 (cm/s). 깊을수록 빠름
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveSeaSpeed = 1200.f;

	// 파도가 처음 보이는 거리 (cm). 파도 구역 바다 쪽 끝 기준
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveSeaDistance = 30000.f;

	// 처음 보일 때 높이 비율. 얕아질수록 높아짐
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wave")
	float WaveSeaHeightRatio = 0.4f;

	// 물살 속도 (cm/s)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Current")
	float CurrentSpeed = 40.f;

	// 자재가 물살 속도까지 붙는 가속도
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Current")
	float CurrentAcceleration = 20.f;

	// 상류 쪽 이 거리 안에 막힌 게 있으면 물살 약해짐
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Current")
	float CurrentShelterDistance = 800.f;

	// 앞쪽 이 거리 안에 벽 있으면 벽 따라 흐름
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Current")
	float CurrentWallDistance = 100.f;

	// 배율 1 기준 자재 가속도
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wind")
	float WindBaseAcceleration = 50.f;

	// 배율 1 기준 캐릭터 밀림 속도. 걷기 속도에 더해짐
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wind")
	float WindCharacterSpeed = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wind")
	TArray<FSOWindTier> WindTiers;

	// 바람 쪽으로 이 거리 안에 막힌 게 있으면 안 받음
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wind")
	float WindShelterDistance = 1000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gust")
	float GustInterval = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gust")
	float GustWarningTime = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gust")
	float GustDuration = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gust")
	float GustMultiplier = 3.f;

	// 바람·파도·물살이 판자(물리 물체)를 미는 거리 (cm). 살아 있는 플레이어 누구에게서도 이보다 먼 판자는 밀지 않고 잠든 채로 둔다.
	// 멀리서 판자가 한꺼번에 깨어나면 물리·틱·복제·그림자 갱신이 같이 늘어난다. 0 이하 = 제한 없음
	// 파도에 본드가 풀리거나 손에서 놓치는 것은 거리와 상관없이 그대로 일어난다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Performance")
	float HazardPlankPlayerRange = 4000.f;
};
