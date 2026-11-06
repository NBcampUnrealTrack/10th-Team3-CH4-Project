#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "SOResourceSpawnRow.generated.h"

// 자원 종류별 개수·확률. 전체 수량은 TotalResourceCount
USTRUCT(BlueprintType)
struct FSOResourceSpawnRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource")
	TSoftClassPtr<AActor> ResourceClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource", meta = (ClampMin = "0"))
	float Weight = 1.f;

	// 판마다 무조건 배치할 개수
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource", meta = (ClampMin = "0"))
	int32 MinCount = 0;

	// 0이면 제한 없음
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Resource", meta = (ClampMin = "0"))
	int32 MaxCount = 0;
};
