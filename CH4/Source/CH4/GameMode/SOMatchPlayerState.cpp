#include "GameMode/SOMatchPlayerState.h"
#include "Net/UnrealNetwork.h"

void ASOMatchPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, bIsDead);
	DOREPLIFETIME(ThisClass, RescueCount);
}

void ASOMatchPlayerState::OnRep_PlayerMatchData()
{
	OnPlayerMatchDataChanged.Broadcast();
}

void ASOMatchPlayerState::NotifyPlayerMatchDataChanged()
{
	ForceNetUpdate();
	OnRep_PlayerMatchData();
}

void ASOMatchPlayerState::SetDead(bool bDead)
{
	if (!HasAuthority() || bIsDead == bDead)
	{
		return;
	}
	bIsDead = bDead;
	NotifyPlayerMatchDataChanged();
}

void ASOMatchPlayerState::AddRescue()
{
	if (!HasAuthority())
	{
		return;
	}
	++RescueCount;
	NotifyPlayerMatchDataChanged();
}

void ASOMatchPlayerState::CopyProperties(APlayerState* PlayerState)
{
	Super::CopyProperties(PlayerState);
	if (ASOMatchPlayerState* MatchPlayerState = Cast<ASOMatchPlayerState>(PlayerState))
	{
		MatchPlayerState->bIsDead = bIsDead;
		MatchPlayerState->RescueCount = RescueCount;
	}
}

void ASOMatchPlayerState::OverrideWith(APlayerState* PlayerState)
{
	Super::OverrideWith(PlayerState);
	if (const ASOMatchPlayerState* MatchPlayerState = Cast<ASOMatchPlayerState>(PlayerState))
	{
		bIsDead = MatchPlayerState->bIsDead;
		RescueCount = MatchPlayerState->RescueCount;
		NotifyPlayerMatchDataChanged();
	}
}

void ASOMatchPlayerState::Reset()
{
	Super::Reset();
	if (!HasAuthority() || (!bIsDead && RescueCount == 0))
	{
		return;
	}

	bIsDead = false;
	RescueCount = 0;
	NotifyPlayerMatchDataChanged();
}
