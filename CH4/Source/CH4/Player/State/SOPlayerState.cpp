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
	bIsClimb = false;
}

void ASOPlayerState::StartDrain(float Temp)
{
	if (CurrentStamina <= 0.0f)
	{
		bCanRun = false;
		bIsClimb = false;
		return;
	}

	FTimerManager& TM = GetWorldTimerManager();
	TM.ClearTimer(RegenTimer);

	if (!TM.IsTimerActive(DrainTimer))
	{
		FTimerDelegate Delegate = FTimerDelegate::CreateUObject(this, &ASOPlayerState::DrainStamina, Temp);
		TM.SetTimer(DrainTimer, Delegate, TimerInterval, true);
	}
}

void ASOPlayerState::ChangeDrain(float Temp)
{
	if (CurrentStamina <= 0.0f)
	{
		bCanRun = false;
		bIsClimb = false;
		return;
	}

	FTimerManager& TM = GetWorldTimerManager();

	// 같은 값으로 이미 돌고 있으면 리셋하지 않음
	if (TM.IsTimerActive(DrainTimer) && FMath::IsNearlyEqual(CurrentDrain, Temp))
	{
		return;
	}
	CurrentDrain = Temp;

	TM.ClearTimer(DrainTimer);
	FTimerDelegate Delegate = FTimerDelegate::CreateUObject(this, &ASOPlayerState::DrainStamina, Temp);
	TM.SetTimer(DrainTimer, Delegate, TimerInterval, true);
}

void ASOPlayerState::StopDrain()
{}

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
		TM.SetTimer(RegenTimer, this, &ASOPlayerState::RegenStamina, TimerInterval, true, 3.0f);
	}
}

void ASOPlayerState::DrainStamina(float Temp)
{
	const APawn * Pawn = GetPawn();
	// 등반 중이거나 판자를 지지(손으로 잡기) 중이면 움직이지 않아도 스태미나가 깎인다
	if (IsValid(Pawn) && !bIsClimb && !bIsSupporting)
	{
		if (Pawn->GetVelocity().SizeSquared2D() < FMath::Square(100.0f))
		{
			return;
		}
	}

	CurrentStamina = CurrentStamina - Temp * TimerInterval;
	GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Green, FString::Printf(TEXT("%.2f"), CurrentStamina));
	if (CurrentStamina <= 0.0f)
	{
		CurrentStamina = 0.0f;
		bCanRun = false;
		GetWorldTimerManager().ClearTimer(DrainTimer);
		StartRegenStamina();
	}
}

void ASOPlayerState::RegenStamina()
{
	CurrentStamina += RegenDelay;
	GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Red, FString::Printf(TEXT("%.2f"), CurrentStamina));
	if (CurrentStamina >= MaxStamina - MinusStamina)
	{
		CurrentStamina = MaxStamina - MinusStamina;
		bCanRun = true;
		GetWorldTimerManager().ClearTimer(RegenTimer);
	}
}
