#include "GameMode/SOGameState.h"

#include "GameMode/SOMatchPlayerState.h"
#include "Net/UnrealNetwork.h"

void ASOGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, MatchId);
	DOREPLIFETIME(ThisClass, MatchStartTime);
	DOREPLIFETIME(ThisClass, MatchEndTime);
	DOREPLIFETIME(ThisClass, ClearTime);
	DOREPLIFETIME(ThisClass, Readiness);
}

void ASOGameState::SetReadiness(const FSOMatchReadiness& Value)
{
	if (HasAuthority())
	{
		Readiness = Value;
		NotifyMatchDataChanged();
	}
}

void ASOGameState::OnRep_MatchData()
{
	OnMatchDataChanged.Broadcast();
}

void ASOGameState::NotifyMatchDataChanged()
{
	ForceNetUpdate();
	OnRep_MatchData();
}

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
	if (!HasAuthority() || MatchId == NewMatchId)
	{
		return;
	}
	MatchId = NewMatchId;
	NotifyMatchDataChanged();
}

void ASOGameState::SetMatchStartTime(double Time)
{
	if (!HasAuthority() || (MatchStartTime == Time && MatchEndTime == -1.0))
	{
		return;
	}
	MatchStartTime = Time;
	MatchEndTime = -1.0;
	NotifyMatchDataChanged();
}

void ASOGameState::SetMatchEndTime(double Time)
{
	// 시작 전이거나 이미 끝났으면 그대로
	if (HasAuthority() && MatchStartTime >= 0.0 && MatchEndTime < 0.0)
	{
		MatchEndTime = Time;
		NotifyMatchDataChanged();
	}
}

void ASOGameState::SetClearTime(float Time)
{
	if (!HasAuthority() || ClearTime == Time)
	{
		return;
	}
	ClearTime = Time;
	NotifyMatchDataChanged();
}

void ASOGameState::ResetTimes()
{
	if (!HasAuthority() || (MatchStartTime == -1.0 && MatchEndTime == -1.0 && ClearTime == -1.f))
	{
		return;
	}
	MatchStartTime = -1.0;
	MatchEndTime = -1.0;
	ClearTime = -1.f;
	NotifyMatchDataChanged();
}

void ASOGameState::OnRep_MatchState()
{
	Super::OnRep_MatchState();

	OnMatchPhaseChanged.Broadcast(GetMatchPhase());
	OnMatchDataChanged.Broadcast();
}

void ASOGameState::Reset()
{
	Super::Reset();

	ResetTimes();
}
