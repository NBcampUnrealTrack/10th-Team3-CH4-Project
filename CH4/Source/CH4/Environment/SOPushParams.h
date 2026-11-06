#pragma once

#include "CoreMinimal.h"
#include "SOPushParams.generated.h"

UENUM(BlueprintType)
enum class ESOPushSource : uint8
{
	Wave,
	Wind,
	Gust,
	Current
};

// 파도는 Displacement, 바람·돌풍은 Acceleration 사용
USTRUCT(BlueprintType)
struct FSOPushParams
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Environment")
	ESOPushSource Source = ESOPushSource::Wave;

	// 파도·돌풍 번호 (기본 바람은 0)
	UPROPERTY(BlueprintReadOnly, Category = "Environment")
	int32 EventIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Environment")
	FVector Displacement = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Environment")
	float Duration = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Environment")
	FVector Acceleration = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Environment")
	float DeltaSeconds = 0.f;
};
