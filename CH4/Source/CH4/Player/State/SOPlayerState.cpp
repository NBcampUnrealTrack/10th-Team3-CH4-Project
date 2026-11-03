// SOPlayerState.cpp


#include "Player/State/SOPlayerState.h"

#include "TimerManager.h"
#include "GameFramework/Pawn.h"

ASOPlayerState::ASOPlayerState()
{
	MaxStamina = 100.0f;
	CurrentStamina = MaxStamina;
	MinusStamina = 0.0f;

	bCanRun = true;
}

void ASOPlayerState::StartRunDrain()
{
	if (CurrentStamina <= 0.0f)
	{
		bCanRun = false;
		return;
	}

	FTimerManager& TM = GetWorldTimerManager();
	TM.ClearTimer(RegenTimer);

	if (!TM.IsTimerActive(DrainTimer))
	{
		TM.SetTimer(DrainTimer, this, &ASOPlayerState::DrainStamina, TimerInterval, true);
	}
}

void ASOPlayerState::StartRegenStamina()
{
	if (CurrentStamina >= MaxStamina - MinusStamina)
	{
		bCanRun = true;
		return;
	}

	FTimerManager& TM = GetWorldTimerManager();
	TM.ClearTimer(DrainTimer);
	if(!TM.IsTimerActive(RegenTimer))
	{
		TM.SetTimer(RegenTimer, this, &ASOPlayerState::RegenStamina, TimerInterval, true);
	}
}

void ASOPlayerState::DrainStamina()
{
	if (const APawn* Pawn = GetPawn())
	{
		if (Pawn->GetVelocity().SizeSquared2D() < FMath::Square(100.0f))
		{
			return;
		}
	}

	CurrentStamina -= DrainRunPerSec * TimerInterval;
	GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Green, FString::Printf(TEXT("%.2f"), CurrentStamina));
	if (CurrentStamina <= 0.0f)
	{
		bCanRun = false;
		GetWorldTimerManager().ClearTimer(DrainTimer);
		StartRegenStamina();
	}
}

void ASOPlayerState::RegenStamina()
{
	CurrentStamina += RegenDelay;
	GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Red, FString::Printf(TEXT("%.2f"), CurrentStamina));
	if (CurrentStamina >= MaxStamina)
	{
		bCanRun = true;
		GetWorldTimerManager().ClearTimer(RegenTimer);
	}
}
