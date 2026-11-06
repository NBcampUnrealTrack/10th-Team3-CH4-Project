#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SOHoldInterface.generated.h"

class UPrimitiveComponent;

UINTERFACE(MinimalAPI, BlueprintType)
class USOHoldInterface : public UInterface
{
	GENERATED_BODY()
};

// 지금 잡고 있는 건물·구조물. 로프, 동료는 반환 안 함
class CH4_API ISOHoldInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Environment")
	UPrimitiveComponent* GetHeldComponent() const;
};
