// HoldingPipeComponent.cpp


#include "Player/Component/SOHoldingPipeComponent.h"

#include "Player/Character/SOPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Animation/SOAnimInstance.h"
#include "Net/UnrealNetwork.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"

// 파이프 잡기 판정 선. 평소에는 그리지 않는다 (개발 확인용)
static TAutoConsoleVariable<bool> CVarDebugPipe(
	TEXT("so.Debug.Pipe"),
	false,
	TEXT("1 = draw the pipe grab traces."));

namespace
{
	constexpr float PipeCapsuleClearance = 2.f;
}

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

void USOHoldingPipeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetPipeMeshOffsetEnabled(false);
	Super::EndPlay(EndPlayReason);
}

void USOHoldingPipeComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USOHoldingPipeComponent, bHasPipe);
}

bool USOHoldingPipeComponent::TryGrab()
{
	// Triggered input can call this again while the mouse button is held.
	// Keep the original grab position and do not stop an ongoing climb.
	if (bHasPipe)
	{
		return true;
	}
	if (!IsValid(OwnerActor))
	{
		return false;
	}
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
	if (CVarDebugPipe.GetValueOnGameThread())
	{
		DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Green : FColor::Red, false, 1.f, 0, 2.f);
	}

	AActor* HitPipe = HitReult.GetActor();
	if (!bHit || !IsValid(HitPipe) || !HitPipe->ActorHasTag(TEXT("Pipe")))
	{
		return false;
	}

	const FVector OutDir = HitReult.ImpactNormal.GetSafeNormal2D();
	if (OutDir.IsNearlyZero())
	{
		return false;
	}

	// The actor location is the capsule CENTER, not its surface. Snapping it
	// onto ImpactPoint embeds it in the pipe, so the first movement pushes it out.
	const float CapsuleGap = OwnerActor->GetCapsuleComponent()->GetScaledCapsuleRadius() + PipeCapsuleClearance;
	FVector TargetLoc = HitReult.ImpactPoint + OutDir * CapsuleGap;
	TargetLoc.Z = OwnerActor->GetActorLocation().Z;
	const FRotator TargetRot(0.f, (-OutDir).Rotation().Yaw, 0.f);
	OwnerActor->SetActorLocationAndRotation(TargetLoc, TargetRot, true);

	CurrentPipe = HitPipe;
	bHasPipe = true;
	GrabPipe();
	if (!OwnerActor->HasAuthority())
	{
		// A sweep can stop short of the requested target. Send the actual grab
		// transform so the server starts climbing from the same position.
		Server_GrabPipe(OwnerActor->GetActorLocation(), OwnerActor->GetActorRotation(), HitPipe);
	}

	return bHasPipe;
}

void USOHoldingPipeComponent::GrabPipe()
{
	SetPipeMeshOffsetEnabled(true);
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

void USOHoldingPipeComponent::SetPipeMeshOffsetEnabled(bool bEnabled)
{
	if (!IsValid(OwnerActor) || bPipeMeshOffsetApplied == bEnabled)
	{
		return;
	}
	USkeletalMeshComponent* Mesh = OwnerActor->GetMesh();
	if (!Mesh || !Mesh->GetAttachParent())
	{
		return;
	}

	FVector OffsetDelta = -AppliedPipeMeshOffset;
	if (bEnabled)
	{
		// Keep the collision capsule outside the pipe, but restore the visual
		// position from before capsule clearance was added to the grab location.
		const float ForwardDistance = OwnerActor->GetCapsuleComponent()->GetScaledCapsuleRadius()
			+ PipeCapsuleClearance + PipeGripForwardOffset;
		AppliedPipeMeshOffset = Mesh->GetAttachParent()->GetComponentTransform().InverseTransformVector(
			OwnerActor->GetActorForwardVector() * ForwardDistance);
		OffsetDelta = AppliedPipeMeshOffset;
	}

	// Preserve any in-progress network smoothing, and move its target too.
	// Otherwise remote characters are pulled back to the old mesh offset.
	const FVector NewBaseOffset = OwnerActor->GetBaseTranslationOffset() + OffsetDelta;
	Mesh->SetRelativeLocation(Mesh->GetRelativeLocation() + OffsetDelta);
	OwnerActor->CacheInitialMeshOffset(NewBaseOffset, OwnerActor->GetBaseRotationOffset().Rotator());
	bPipeMeshOffsetApplied = bEnabled;
	if (!bEnabled)
	{
		AppliedPipeMeshOffset = FVector::ZeroVector;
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
	if (CVarDebugPipe.GetValueOnGameThread())
	{
		DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Green : FColor::Red, false, 0.1f);
	}

	return bHit && Hit.GetActor() && Hit.GetActor()->ActorHasTag(TEXT("Pipe"));
}

void USOHoldingPipeComponent::ExitPipe()
{
	SetPipeMeshOffsetEnabled(false);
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
		// 여기서 ExitPipe()를 부르면 이미 내린 쪽에서 한 번 더 튕기고 서버 RPC가 다시 나가므로, 상태와 애니메이션만 맞춘다
		SetPipeMeshOffsetEnabled(false);
		OwnerActor->SetActorRotation(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f));
		OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		OwnerActor->bUseControllerRotationYaw = true;
		CurrentPipe = nullptr;
		if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
		{
			AnimInst->SetIsPipeGrab(false);
		}
	}
}

void USOHoldingPipeComponent::Server_ExitPipe_Implementation()
{
	SetPipeMeshOffsetEnabled(false);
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


