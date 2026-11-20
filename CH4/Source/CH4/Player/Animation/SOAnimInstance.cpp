// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/Animation/SOAnimInstance.h"

#include "Player/Character/SOPlayerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "KismetAnimationLibrary.h"
#include "Player/Component/SOParkourComponent.h"

void USOAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	OwnerCharacter = Cast<ASOPlayerCharacter>(GetOwningActor());
	Speed =0.0f;
	if (IsValid(OwnerCharacter))
	{
		OwnerCharacterMovementComp = OwnerCharacter->GetCharacterMovement();
		OwnerCharacter->SetAnimSpeed(500.0f);
	}

	
}

void USOAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!IsValid(OwnerCharacter) || !IsValid(OwnerCharacterMovementComp))
	{
		return;
	}

	Velocity = OwnerCharacterMovementComp->Velocity;
	GroundSpeed = FVector(Velocity.X, Velocity.Y, 0.0f).Size();
	bShouldMove = ((OwnerCharacterMovementComp->GetCurrentAcceleration().IsNearlyZero()) == false) && (3.0f < GroundSpeed);
	bIsFalling = OwnerCharacterMovementComp->IsFalling();

	Direction = UKismetAnimationLibrary::CalculateDirection(OwnerCharacter->GetVelocity(), OwnerCharacter->GetActorRotation());

	//Speed = OwnerCharacter->GetCurrentAnimSpeed();

	//bIsLedgeGrab = OwnerCharacter->GetParkourComponent()->GetbIsGrabbed();
	//bIsPipeGrab = OwnerCharacter->GetHoldingPipeComponent()->GetbHasPipe();

}
