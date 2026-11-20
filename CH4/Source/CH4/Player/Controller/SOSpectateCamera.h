// ============================================================================
// SOSpectateCamera.h
//
// [역할]
//   죽은 플레이어가 살아 있는 팀원을 3인칭으로 보는 카메라. 스프링 암으로 벽에 막히면 당겨진다.
//   ASOPlayerController 가 로컬에서만 띄우고 매 프레임 위치(팀원 머리 위)와 회전(마우스 궤도)을 넣어 준다.
//   복제하지 않는다.
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SOSpectateCamera.generated.h"

class UCameraComponent;
class USpringArmComponent;

UCLASS(NotPlaceable, Transient)
class CH4_API ASOSpectateCamera : public AActor
{
	GENERATED_BODY()

public:
	ASOSpectateCamera();

	USpringArmComponent* GetArm() const { return Arm; }

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpringArmComponent> Arm;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;
};
