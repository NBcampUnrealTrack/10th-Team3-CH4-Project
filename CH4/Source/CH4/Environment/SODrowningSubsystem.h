// ============================================================================
// SODrowningSubsystem.h
//
// [역할]
//   물에 빠지면 쓰러진다.
//   경기 중에 캐릭터 허리(캡슐 가운데)가 차오르는 수면(ASOWaterRise::GetWaterZAtTime) 아래로 내려가면 서버가 ASOGameMode::KillPlayer.
//   발만 닿는 정도로는 죽지 않는다. 파도 때 잠깐 오르는 수면(Surge)은 보지 않는다: 파도는 밀기만 하고 죽이지 않는다.
//
// [네트워크]
//   서버에서만 돈다. 죽음은 GameMode → PlayerState 복제로 클라이언트에 전해진다.
//
// [조절] (콘솔 변수)
//   so.Drown.Depth 0          허리 기준에서 이만큼(cm) 더 잠겨야 쓰러진다 (음수면 더 일찍)
//   so.Drown.Debug 1          판정 수면을 내 캐릭터 주변에 파란 판으로 그리고, 바다 액터 값(기준·상승)을 화면에 띄운다
//   so.Drown.WaterOffset 0    [치트] 판정용 수면을 이만큼(cm) 올린다. 테스트: so.Drown.WaterOffset 100000
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SODrowningSubsystem.generated.h"

class ASOWaterRise;

UCLASS()
class CH4_API USODrowningSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	void DrawDebug(float WaterZ) const;

	TWeakObjectPtr<ASOWaterRise> WaterRise;
	float NextWaterSearchTime = 0.f;
};
