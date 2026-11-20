// ============================================================================
// SOHazardCameraModifier.h
//
// 돌풍·파도 때 화면을 살짝 흔드는 카메라 모디파이어 (로컬 화면 전용).
// AddShake(세기, 시간) 로 흔들림을 걸면 시간이 지나며 잦아든다. 겹치면 센 쪽을 따른다.
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraModifier.h"
#include "SOHazardCameraModifier.generated.h"

UCLASS()
class CH4_API USOHazardCameraModifier : public UCameraModifier
{
	GENERATED_BODY()

public:
	// Strength 1 = 파도에 맞았을 때 정도 (최대 약 1.6도 흔들림)
	void AddShake(float Strength, float Duration);

	virtual bool ModifyCamera(float DeltaTime, struct FMinimalViewInfo& InOutPOV) override;

private:
	float Strength = 0.f;
	float Remaining = 0.f;
	float Duration = 0.f;
	float Clock = 0.f;
};
