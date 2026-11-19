// ============================================================================
// SOPlankWaveSubsystem.h
//
// [역할]
//   (서버) 파도가 닿으면 판자 쪽 처리를 한 번에 한다: 손에서 놓치기, 본드 접합 풀기, 연쇄 붕괴, 날려 보내기.
//   파도 디렉터(ASOWaveDirector)의 OnWaveHit 를 구독할 뿐 디렉터 코드는 바꾸지 않는다.
//   디렉터는 OnWaveHit 를 방송하기 직전에 플레이어와 이미 물리로 움직이던 판자를 민다(ApplyWave).
//   여기서는 그 뒤에 고정·운반 중이던 판자를 처리하고, 새로 물리가 켜진 판자만 따로 날린다.
//
// [테스트] so.Plank.TestWave <마루 높이 오프셋 cm> : 경기 없이 지금 위치에서 파도를 맞힌다 (치트)
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SOPlankWaveSubsystem.generated.h"

class ASOWaveDirector;

UCLASS()
class CH4_API USOPlankWaveSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// 파도 디렉터 위치·방향으로 지금 파도를 맞힌다 (테스트용, 디렉터가 없으면 +X 방향·영역 제한 없음)
	void ApplyWaveNow(float CrestZ);

private:
	UFUNCTION()
	void HandleWaveHit(int32 WaveIndex, float CrestZ);

	void BindDirector();

	TWeakObjectPtr<ASOWaveDirector> WaveDirector;
	FTimerHandle BindRetryTimer;
};
