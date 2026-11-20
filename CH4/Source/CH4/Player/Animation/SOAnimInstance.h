// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SOAnimInstance.generated.h"


class ASOPlayerCharacter;
class UCharacterMovementComponent;

UCLASS()
class CH4_API USOAnimInstance : public UAnimInstance
{
	GENERATED_BODY()
	
public:
	virtual void NativeInitializeAnimation() override;

	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	UPROPERTY()
	TObjectPtr<ASOPlayerCharacter> OwnerCharacter;

	UPROPERTY()
	TObjectPtr<UCharacterMovementComponent> OwnerCharacterMovementComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	FVector Velocity;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	float GroundSpeed;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	float Direction;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	float Speed;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	uint8 bShouldMove : 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	uint8 bIsFalling : 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	uint8 bIsLedgeGrab : 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	uint8 bIsPipeGrab : 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	uint8 bHasSomething : 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	uint8 bIsAttach : 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	FVector LeftHandLoc;
public:
	void SetLeftHandLoc(FVector Loc) { LeftHandLoc = Loc; }
	FVector GetLeftHandLoc() { return LeftHandLoc; }

	void SetSpeed(float Temp) { Speed = Temp; }
	void SetIsLedgeGrab(bool Temp) { bIsLedgeGrab = Temp; }
	void SetIsPipeGrab(bool Temp) { bIsPipeGrab = Temp; }
	void SetHasSomething(bool Temp) { bHasSomething = Temp; }
	void SetIsAttach(bool Temp) { bIsAttach = Temp; }
};
