#pragma once

#include "CoreMinimal.h"
#include "Engine/TriggerBox.h"
#include "SOMapBoundary.generated.h"

// 들어온 플레이어는 맵 밖 이탈로 사망 처리
UCLASS()
class CH4_API ASOMapBoundary : public ATriggerBox
{
	GENERATED_BODY()

public:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;
};
