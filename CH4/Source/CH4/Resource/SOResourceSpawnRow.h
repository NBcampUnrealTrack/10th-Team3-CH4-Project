#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "SOResourceSpawnRow.generated.h"

// 그룹마다 배치할 개수. 위치는 그룹 태그 TargetPoint 중 랜덤
USTRUCT(BlueprintType)
struct FSOResourceSpawnRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource")
	TSoftClassPtr<AActor> ResourceClass;

	// TargetPoint 태그에서 접두사 뺀 이름
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource")
	FName Group;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource", meta = (ClampMin = "1"))
	int32 Count = 1;

	// 줍기 아이템 묶음 수량. 0이면 기본값
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource", meta = (ClampMin = "0"))
	int32 Quantity = 0;
};
