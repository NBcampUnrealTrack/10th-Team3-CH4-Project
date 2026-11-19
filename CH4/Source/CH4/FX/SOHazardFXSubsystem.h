// ============================================================================
// SOHazardFXSubsystem.h
//
// 바람·파도 감독이 있는 게임 월드에 ASOHazardFX(로컬 연출 액터)를 하나 띄운다.
// 데디케이티드 서버에는 띄우지 않는다. 맵에 따로 놓을 것이 없다.
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SOHazardFXSubsystem.generated.h"

class ASOHazardFX;

UCLASS()
class CH4_API USOHazardFXSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<ASOHazardFX> HazardFX;
};
