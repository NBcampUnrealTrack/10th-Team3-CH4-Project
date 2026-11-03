#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "NetworkTestCharacter.generated.h"

// Minimal visible CMC pawn for connection checks, not the game's character.
UCLASS(NotBlueprintable)
class CH4_API ANetworkTestCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ANetworkTestCharacter();
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void BeginPlay() override;

private:
	void Forward(float Value);
	void Right(float Value);
	void Turn(float Value);
	void BeginTestJump();
	void RefreshMovementGate();
	bool bMovementUnlocked = false;
};
