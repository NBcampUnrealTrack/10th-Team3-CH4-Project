#pragma once

#include "CoreMinimal.h"
#include "Environment/SOPushParams.h"
#include "UObject/Interface.h"
#include "SOPushableInterface.generated.h"

class UPrimitiveComponent;

UINTERFACE(MinimalAPI, BlueprintType)
class USOPushableInterface : public UInterface
{
	GENERATED_BODY()
};

// 밀림을 직접 처리할 때 구현. false 반환하면 기본 밀림 적용
class CH4_API ISOPushableInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Environment")
	bool HandlePush(const FSOPushParams& PushParams, UPrimitiveComponent* HitComponent);
};
