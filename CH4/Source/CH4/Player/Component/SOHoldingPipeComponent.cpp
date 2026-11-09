// HoldingPipeComponent.cpp


#include "Player/Component/SOHoldingPipeComponent.h"

#include "Player/Character/SOPlayerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"

USOHoldingPipeComponent::USOHoldingPipeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	CurrentPipe = nullptr;
}


void USOHoldingPipeComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerActor = Cast<ASOPlayerCharacter>(GetOwner());
}

bool USOHoldingPipeComponent::TryGrab()
{
	APlayerController* PC = Cast<APlayerController>(OwnerActor->GetController());
	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot); 
	const FVector Start = ViewLoc;
	const FVector End = Start + ViewRot.Vector() * 100.0f;

	FHitResult HitReult;
	FCollisionQueryParams Params;

	Params.AddIgnoredActor(OwnerActor);

	const bool bHit = GetWorld()->LineTraceSingleByChannel(HitReult, Start, End, ECC_Visibility, Params);
	DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Green : FColor::Red, false, 1.f, 0, 2.f);

	if (bHit)
	{
		if (HitReult.GetActor()->ActorHasTag(TEXT("Pipe")))
		{
			CurrentPipe = HitReult.GetActor();
			const float DesiredGap = 40.f;
			const FVector Loc = OwnerActor->GetActorLocation();
			const float CurrentGap = FVector::Dist2D(HitReult.ImpactPoint, Loc);
			
			if (DesiredGap < CurrentGap)
			{
				const FVector OutDir = HitReult.ImpactNormal.GetSafeNormal2D();
				FVector TargetLoc = HitReult.ImpactPoint + OutDir * DesiredGap;
				TargetLoc.Y = Loc.Y;
				TargetLoc.Z = Loc.Z;
				OwnerActor->SetActorLocation(TargetLoc, true);
			}

			return true;
		}
	}

	return false;
}

void USOHoldingPipeComponent::GrabPipe()
{
	UCharacterMovementComponent* MoveComp = OwnerActor->GetCharacterMovement();

	MoveComp->StopMovementImmediately();
	MoveComp->SetMovementMode(MOVE_Flying);
	MoveComp->MaxFlySpeed = 25.0f;
	MoveComp->BrakingDecelerationFlying = 2048.0f;
}

bool USOHoldingPipeComponent::IsPipeInFront()
{
	const FName SockeName = TEXT("CheckPipe");
	if (!OwnerActor->GetMesh()->DoesSocketExist(SockeName)) return true;

	const FVector PipeDir = (CurrentPipe->GetActorLocation() - OwnerActor->GetActorLocation()).GetSafeNormal2D();
	FVector Start = OwnerActor->GetActorLocation();
	Start.Z = OwnerActor->GetMesh()->GetSocketLocation(SockeName).Z;
	const FVector End = Start + PipeDir * 100.0f;

	FHitResult Hit;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(OwnerActor);

	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params);
	DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Green : FColor::Red, false, 0.1f);

	return bHit && Hit.GetActor() && Hit.GetActor()->ActorHasTag(TEXT("Pipe"));
}

void USOHoldingPipeComponent::ExitPipe()
{
	UCharacterMovementComponent* MoveComp = OwnerActor->GetCharacterMovement();
	MoveComp->SetMovementMode(MOVE_Falling);

	OwnerActor->LaunchCharacter(OwnerActor->GetActorForwardVector() * 200.0f + FVector(0.0f, 0.0f, 300.f), true, true);
	CurrentPipe = nullptr;
}


