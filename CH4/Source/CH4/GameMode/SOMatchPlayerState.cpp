#include "GameMode/SOMatchPlayerState.h"

void ASOMatchPlayerState::SetDead(bool bDead)
{
	bIsDead = bDead;
}

void ASOMatchPlayerState::AddRescue()
{
	++RescueCount;
}

void ASOMatchPlayerState::Reset()
{
	Super::Reset();

	bIsDead = false;
	RescueCount = 0;
}
