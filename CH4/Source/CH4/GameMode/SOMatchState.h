#pragma once

#include "CoreMinimal.h"
#include "SOMatchState.generated.h"

// InProgress 이후 단계
namespace SOMatchState
{
	CH4_API extern const FName ClearCinematic;
	CH4_API extern const FName ClearResult;
	CH4_API extern const FName FailResult;
}

UENUM(BlueprintType)
enum class ESOMatchPhase : uint8
{
	None,
	WaitingToStart,
	InProgress,
	ClearCinematic,
	ClearResult,
	FailResult
};

namespace SOMatchState
{
	CH4_API ESOMatchPhase ToPhase(FName State);
}
