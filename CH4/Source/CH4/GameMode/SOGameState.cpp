#include "GameMode/SOGameState.h"

#include "GameMode/SOMatchPlayerState.h"

ESOMatchPhase ASOGameState::GetMatchPhase() const
{
	return SOMatchState::ToPhase(GetMatchState());
}

float ASOGameState::GetMatchTime() const
{
	if (MatchStartTime < 0.0)
	{
		return 0.f;
	}

	const double EndTime = MatchEndTime >= 0.0 ? MatchEndTime : GetServerWorldTimeSeconds();
	return static_cast<float>(FMath::Max(0.0, EndTime - MatchStartTime));
}

int32 ASOGameState::GetAlivePlayerCount() const
{
	int32 Count = 0;
	for (const APlayerState* PlayerState : PlayerArray)
	{
		const ASOMatchPlayerState* MatchPlayerState = Cast<ASOMatchPlayerState>(PlayerState);
		if (MatchPlayerState && !MatchPlayerState->IsOnlyASpectator() && !MatchPlayerState->IsDead())
		{
			++Count;
		}
	}
	return Count;
}

void ASOGameState::SetMatchId(int32 NewMatchId)
{
	MatchId = NewMatchId;
}

void ASOGameState::SetMatchStartTime(double Time)
{
	MatchStartTime = Time;
	MatchEndTime = -1.0;
}

void ASOGameState::SetMatchEndTime(double Time)
{
	// 시작 전이거나 이미 끝났으면 그대로
	if (MatchStartTime >= 0.0 && MatchEndTime < 0.0)
	{
		MatchEndTime = Time;
	}
}

void ASOGameState::SetClearTime(float Time)
{
	ClearTime = Time;
}

void ASOGameState::ResetTimes()
{
	MatchStartTime = -1.0;
	MatchEndTime = -1.0;
	ClearTime = -1.f;
}

void ASOGameState::OnRep_MatchState()
{
	Super::OnRep_MatchState();

	OnMatchPhaseChanged.Broadcast(GetMatchPhase());
}

void ASOGameState::Reset()
{
	Super::Reset();

	ResetTimes();
}
