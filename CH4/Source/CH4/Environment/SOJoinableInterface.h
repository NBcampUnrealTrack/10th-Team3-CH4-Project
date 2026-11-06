#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SOJoinableInterface.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class USOJoinableInterface : public UInterface
{
	GENERATED_BODY()
};

// 접합된 자재를 잡고 있으면 안 밀림
class CH4_API ISOJoinableInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Environment")
	bool IsJoined() const;
};
