#include "GameMode/SOMatchState.h"

#include "GameFramework/GameMode.h"

namespace SOMatchState
{
	const FName ClearCinematic(TEXT("ClearCinematic"));
	const FName ClearResult(TEXT("ClearResult"));
	const FName FailResult(TEXT("FailResult"));

	ESOMatchPhase ToPhase(FName State)
	{
		if (State == MatchState::WaitingToStart)
		{
			return ESOMatchPhase::WaitingToStart;
		}
		if (State == MatchState::InProgress)
		{
			return ESOMatchPhase::InProgress;
		}
		if (State == ClearCinematic)
		{
			return ESOMatchPhase::ClearCinematic;
		}
		if (State == ClearResult)
		{
			return ESOMatchPhase::ClearResult;
		}
		if (State == FailResult)
		{
			return ESOMatchPhase::FailResult;
		}
		return ESOMatchPhase::None;
	}
}
