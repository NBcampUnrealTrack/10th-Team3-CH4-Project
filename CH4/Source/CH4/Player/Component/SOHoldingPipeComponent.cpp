// HoldingPipeComponent.cpp


#include "Player/Component/SOHoldingPipeComponent.h"

#include "Player/Character/SOPlayerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Animation/SOAnimInstance.h"
#include "Net/UnrealNetwork.h"

USOHoldingPipeComponent::USOHoldingPipeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	CurrentPipe = nullptr;
	bHasPipe = false;
	SetIsReplicatedByDefault(true);
}


void USOHoldingPipeComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerActor = Cast<ASOPlayerCharacter>(GetOwner());
}

void USOHoldingPipeComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USOHoldingPipeComponent, bHasPipe);
}

bool USOHoldingPipeComponent::TryGrab()
{
	APlayerController* PC = Cast<APlayerController>(OwnerActor->GetController());
	if (!PC)
	{
		return false;
	}
	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot); 
	const FVector Start = ViewLoc;
	const FVector End = Start + ViewRot.Vector() * 100.0f;
	//const FVector Start = OwnerActor->GetActorLocation();
	//const FVector End = Start + OwnerActor->GetActorForwardVector() * 100.0f;
	FHitResult HitReult;
	FCollisionQueryParams Params;

	Params.AddIgnoredActor(OwnerActor);

	const bool bHit = GetWorld()->LineTraceSingleByChannel(HitReult, Start, End, ECC_Visibility, Params);
	DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Green : FColor::Red, false, 1.f, 0, 2.f);

	if (bHit)
	{
		if (HitReult.GetActor()->ActorHasTag(TEXT("Pipe")))
		{
			const FVector FacingDirection = (-HitReult.ImpactNormal).GetSafeNormal2D();
			if (FacingDirection.IsNearlyZero())
			{
				return false;
			}

			CurrentPipe = HitReult.GetActor();
			const float DesiredGap = 30.f;
			FVector Loc = OwnerActor->GetActorLocation();
			const float CurrentGap = FVector::Dist2D(HitReult.ImpactPoint, Loc);
			FVector TargetLoc = Loc;
			// Initialize for both distance branches and never tilt the capsule toward the surface.
			const FRotator TargetRot = FacingDirection.Rotation();
			if (DesiredGap < CurrentGap)
			{
				TargetLoc = HitReult.ImpactPoint;
				TargetLoc.Z = Loc.Z;
			}
			OwnerActor->SetActorLocationAndRotation(TargetLoc, TargetRot, false);

			bHasPipe =  true;
			if (OwnerActor->bUseControllerRotationYaw)
			{
				OwnerActor->bUseControllerRotationYaw = false;
			}
			GrabPipe();
			if (!OwnerActor->HasAuthority())
			{
				Server_GrabPipe(TargetLoc, TargetRot, HitReult.GetActor());
			}
		}
	}

	return bHasPipe;
}

void USOHoldingPipeComponent::GrabPipe()
{
	OwnerActor->SetActorRotation(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f));
	UCharacterMovementComponent* MoveComp = OwnerActor->GetCharacterMovement();

	MoveComp->StopMovementImmediately();
	MoveComp->SetMovementMode(MOVE_Flying);
	MoveComp->MaxFlySpeed = 25.0f;
	MoveComp->BrakingDecelerationFlying = 2048.0f;
	if (OwnerActor->bUseControllerRotationYaw)
	{
		OwnerActor->bUseControllerRotationYaw = false;
	}
	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetIsPipeGrab(bHasPipe);
	}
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
	OwnerActor->SetActorRotation(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f));
	bHasPipe = false;
	UCharacterMovementComponent* MoveComp = OwnerActor->GetCharacterMovement();
	MoveComp->SetMovementMode(MOVE_Falling);
	if (!OwnerActor->bUseControllerRotationYaw)
	{
		OwnerActor->bUseControllerRotationYaw = true;
	}
	OwnerActor->LaunchCharacter(OwnerActor->GetActorForwardVector() * 200.0f + FVector(0.0f, 0.0f, 300.f), true, true);
	CurrentPipe = nullptr;
	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetIsPipeGrab(bHasPipe);
	}
	if (!OwnerActor->HasAuthority())
	{
		Server_ExitPipe();
	}
}

void USOHoldingPipeComponent::OnRep_GrabPipe()
{
	if (bHasPipe)
	{
		GrabPipe();
	}
	else
	{
		//OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		ExitPipe();
	}
}

void USOHoldingPipeComponent::Server_ExitPipe_Implementation()
{
	OwnerActor->SetActorRotation(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f));
	bHasPipe = false;
	CurrentPipe = nullptr;

	UCharacterMovementComponent* MoveComp = OwnerActor->GetCharacterMovement();
	MoveComp->SetMovementMode(MOVE_Falling);

	OwnerActor->LaunchCharacter(OwnerActor->GetActorForwardVector() * 200.0f + FVector(0.0f, 0.0f, 300.f), true, true);

	if (!OwnerActor->bUseControllerRotationYaw)
	{
		OwnerActor->bUseControllerRotationYaw = true;
	}
	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetIsPipeGrab(bHasPipe);
	}
}

void USOHoldingPipeComponent::Server_GrabPipe_Implementation(FVector TargetLoc, FRotator TargetRot, AActor* GrabbedPipe)
{
	OwnerActor->SetActorLocationAndRotation(TargetLoc, FRotator(0.0f, TargetRot.Yaw, 0.0f), false);

	bHasPipe = true;

	CurrentPipe = GrabbedPipe;
	
	GrabPipe();
}


