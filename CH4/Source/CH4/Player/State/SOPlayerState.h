// SOPlayerState.h

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "SOPlayerState.generated.h"

UENUM(BlueprintType)
enum class ECurrentPlayerState : uint8
{
	None					UMETA(DisplayName = "None"),
	Idle					UMETA(DisplayName = "Idle"),
	Wake					UMETA(DisplayName = "Wake"),
	Run					UMETA(DisplayName = "Run"),
	Jump					UMETA(DisplayName = "Jump"),
	HoldingPipe		UMETA(DisplayName = "HoldingPipe"),
	HoldingObj			UMETA(DisplayName = "HoldingObj"),
	Die					UMETA(DisplayName = "Die"),
};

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
	bool bIsClimb;
	bool bIsSupporting = false;

	float DrainRunPerSec = 20.0f;
	float RegenDelay = 1.0f;
	float TimerInterval = 0.1f;

	float CurrentDrain;
#pragma endregion

public:
	//void SetMaxStamina(float TempStamina);
	//void SetCurrentStamina(float TempStamina);

	float GetMaxStamina() { return MaxStamina; }
	float GetCurrentStamina() { return CurrentStamina; }
	// 최대치에서 감소분(MinusStamina)을 뺀 실제 상한. HUD 표시용
	float GetEffectiveMaxStamina() const { return MaxStamina - MinusStamina; }

	bool GetbCanRun() { return bCanRun; }
	bool GetbIsClimb() { return bIsClimb; }

	void SetbIsClimb(bool Temp) { bIsClimb = Temp; }

	// 판자를 손으로 잡고(지지) 있는 동안 true. 가만히 서 있어도 스태미나가 깎이게 한다 (SOPlayerCharacter가 설정)
	void SetbIsSupporting(bool Temp) { bIsSupporting = Temp; }
	bool GetbIsSupporting() const { return bIsSupporting; }

	void StartDrain(float Temp);
	void ChangeDrain(float Temp);
	void StopDrain();

	void StartRegenStamina();

private:
	FTimerHandle DrainTimer;
	FTimerHandle RegenTimer;
	FTimerHandle MinusTimer;
	FTimerHandle WaitingTimer;

protected:
	void DrainStamina(float Temp);
	
	void RegenStamina();

	void WaitingRegen();
	//void IncreaseMinusStamina();
};
