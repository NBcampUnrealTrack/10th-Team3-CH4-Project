// SOPlayerState.h

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "SOPlayerState.generated.h"


UCLASS()
class CH4_API ASOPlayerState : public APlayerState
{
	GENERATED_BODY()
	
protected:
	ASOPlayerState();

#pragma region BaseState
protected:
	float MaxStamina;

	float CurrentStamina;

	float MinusStamina;

	bool bCanRun;

	float DrainRunPerSec = 20.0f;
	float RegenDelay = 1.0f;
	float TimerInterval = 0.1f;
#pragma endregion

public:
	//void SetMaxStamina(float TempStamina);
	//void SetCurrentStamina(float TempStamina);

	float GetMaxStamina() { return MaxStamina; }
	float GetCurrentStamina() { return CurrentStamina; }

	bool GetbCanRun() { return bCanRun; }

	void StartRunDrain();
	void StartRegenStamina();

private:
	FTimerHandle DrainTimer;
	FTimerHandle RegenTimer;
	FTimerHandle MinusTimer;

protected:
	void DrainStamina();
	
	void RegenStamina();

	//void IncreaseMinusStamina();
};
