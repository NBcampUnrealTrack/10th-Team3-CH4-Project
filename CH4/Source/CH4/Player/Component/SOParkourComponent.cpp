// SOParkourComponent.cpp


#include "Player/Component/SOParkourComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Net/UnrealNetwork.h"
#include "Player/Animation/SOAnimInstance.h"
#include "DrawDebugHelpers.h"
#include "HAL/IConsoleManager.h"

// 턱 잡기 판정 상자·선. 평소에는 그리지 않는다 (개발 확인용)
static TAutoConsoleVariable<bool> CVarDebugParkour(
	TEXT("so.Debug.Parkour"),
	false,
	TEXT("1 = draw the ledge grab sweeps."));


USOParkourComponent::USOParkourComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	
	bIsGrabbed = false;

	SetIsReplicatedByDefault(true);
}

void USOParkourComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerActor = Cast<ACharacter>(GetOwner());
}

void USOParkourComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USOParkourComponent, bIsGrabbed);
}

void USOParkourComponent::StartGrabTrace()
{
	if (!OwnerActor || !OwnerActor->IsLocallyControlled() || bIsGrabbed)
	{
		return;
	}

	if(UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(GrabTraceTimerHandle);
		World->GetTimerManager().SetTimer(GrabTraceTimerHandle, this, &USOParkourComponent::GrabTrace, 0.05f, true);
	}
}

void USOParkourComponent::StopGrabTrace()
{
	if (!OwnerActor || !OwnerActor->IsLocallyControlled())
	{
		return;
	}

	if(UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(GrabTraceTimerHandle);
	}
}

void USOParkourComponent::GrabTrace()
{
	UWorld* World = GetWorld();
	if (!OwnerActor || !World)
	{
		return;
	}
	if (bIsGrabbed || !OwnerActor->GetCharacterMovement()->IsFalling()
		|| OwnerActor->GetCharacterMovement()->Velocity.Z >= 0.0f)
	{
		return;
	}

	// Traversal uses a world-upright capsule, even when recovering from an old tilted state.
	const FRotator TraceRotation(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f);
	const FQuat TraceQuat = TraceRotation.Quaternion();
	FVector ForwardVec = TraceRotation.Vector();
	FVector ActorLoc = OwnerActor->GetActorLocation();

	FVector StartLoc = ActorLoc + (ForwardVec * 30.0f) + FVector(0, 0, 100.0f);
	FVector EndLoc = StartLoc - FVector(0, 0, 50.0f);

	FCollisionShape TopBoxShape = FCollisionShape::MakeBox(FVector(25.0f, 5.0f, 3.0f));
	FHitResult  HitResult;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(OwnerActor);

	bool bHit = GetWorld()->SweepSingleByChannel(HitResult, StartLoc, EndLoc, TraceQuat, ECC_Visibility, TopBoxShape, Params);
	FVector TopBoxExtents = FVector(25.f, 5.f, 1.f);
	FColor TopDebugColor = bHit ? FColor::Green : FColor::Red;
	float TopDebugTime = 2.0f;
	const bool bDrawDebug = CVarDebugParkour.GetValueOnGameThread();
	if (bDrawDebug)
	{
		DrawDebugBox(GetWorld(), StartLoc, TopBoxExtents, TraceQuat, TopDebugColor, false, TopDebugTime, 0, 1.0f);
	}
	if (bHit && HitResult.Distance > 0.0f)
	{
		float GrabZOffset = 10.0f;

		FVector WallStart = FVector(ActorLoc.X, ActorLoc.Y, HitResult.ImpactPoint.Z - GrabZOffset);
		FVector WallEnd = WallStart + (ForwardVec * 100.0f);

		FCollisionShape WallBoxShape = FCollisionShape::MakeBox(FVector(10.0f, 5.0f, 5.0f));
		FHitResult WallHit;
		bool bWallHit = GetWorld()->SweepSingleByChannel(WallHit, WallStart, WallEnd, TraceQuat, ECC_Visibility, WallBoxShape, Params);

		FColor WallDebugColor = bWallHit ? FColor::Cyan : FColor::Black;
		if (bDrawDebug)
		{
			// 시작점에 박스 그리기
			DrawDebugBox(GetWorld(), WallStart, FVector(5.f, 5.f, 5.f), TraceQuat, WallDebugColor, false, 2.0f, 0, 1.0f);
			// 날아간 궤적 그리기
			const FVector WallLineEnd = bWallHit ? WallHit.Location : WallEnd;
			DrawDebugLine(GetWorld(), WallStart, WallLineEnd, WallDebugColor, false, 2.0f, 0, 1.0f);
		}

		if (bWallHit)
		{
			const FVector FacingDirection = (-WallHit.ImpactNormal).GetSafeNormal2D();
			if (WallHit.bStartPenetrating || FacingDirection.IsNearlyZero())
			{
				return;
			}

			AActor* HitActor = HitResult.GetActor();
			if (IsValid(HitActor) == false)
			{
				return;
			}

			FVector Origin, BoxExtent;
			HitActor->GetActorBounds(false, Origin, BoxExtent);

			float GrabHeight = (Origin.Z + BoxExtent.Z) - OwnerActor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();

			FVector GrabOffset = ForwardVec * 10.0f;
			TargetGrabLocation = FVector(WallHit.ImpactPoint.X - GrabOffset.X, WallHit.ImpactPoint.Y - GrabOffset.Y, GrabHeight);

			TargetGrabRotation = FacingDirection.Rotation();

			OwnerActor->GetCharacterMovement()->StopMovementImmediately();
			OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_None);
			if (OwnerActor->bUseControllerRotationYaw)
			{
				OwnerActor->bUseControllerRotationYaw = false;
			}
			
			bIsGrabbed = true;
			if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
			{
				AnimInst->SetIsLedgeGrab(bIsGrabbed);
			}
			StopGrabTrace();
			if(!OwnerActor->HasAuthority())
			{
				Server_Grab(TargetGrabLocation, TargetGrabRotation);
			}

			World->GetTimerManager().SetTimer(GrabTransitionTimerHandle, this, &USOParkourComponent::UpdateGrabTransition, 0.01f, true);
		}
	}
}

void USOParkourComponent::UpdateGrabTransition()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (!OwnerActor || !bIsGrabbed)
	{
		World->GetTimerManager().ClearTimer(GrabTransitionTimerHandle);
		return;
	}
	float DeltaTime = 0.01f;
	float InterpSpeed = 7.5f;

	FVector NewLoc = FMath::VInterpConstantTo(OwnerActor->GetActorLocation(), TargetGrabLocation, DeltaTime, InterpSpeed);
	const FRotator CurrentRotation(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f);
	FRotator NewRot = FMath::RInterpConstantTo(CurrentRotation, TargetGrabRotation, DeltaTime, InterpSpeed);

	OwnerActor->SetActorLocationAndRotation(NewLoc, NewRot);

	if (OwnerActor->GetActorLocation().Equals(TargetGrabLocation, 1.0f) && OwnerActor->GetActorRotation().Equals(TargetGrabRotation, 1.0f))
	{
		World->GetTimerManager().ClearTimer(GrabTransitionTimerHandle);
	}
}

void USOParkourComponent::DetachLedge()
{
	if (bIsGrabbed)
	{
		UWorld* World = GetWorld();
		bIsGrabbed = false;

		OwnerActor->SetActorRotation(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f));
		OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);

		World->GetTimerManager().ClearTimer(GrabTransitionTimerHandle);
		if (!OwnerActor->bUseControllerRotationYaw)
		{
			OwnerActor->bUseControllerRotationYaw = true;
		}

		if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
		{
			AnimInst->SetIsLedgeGrab(bIsGrabbed);
		}

		if (!OwnerActor->HasAuthority())
		{
			Server_StopGrab();
		}

		StartGrabTrace();
	}
}

void USOParkourComponent::OnRep_InGrabbed()
{
	OwnerActor->SetActorRotation(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f));
	OwnerActor->bUseControllerRotationYaw = !bIsGrabbed;
	if (bIsGrabbed)
	{
		OwnerActor->GetCharacterMovement()->StopMovementImmediately();
		OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_None);
		if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
		{
			AnimInst->SetIsLedgeGrab(bIsGrabbed);
		}
	}
	else
	{
		GetWorld()->GetTimerManager().ClearTimer(GrabTransitionTimerHandle);
		OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
		{
			AnimInst->SetIsLedgeGrab(bIsGrabbed);
		}
	}
}

void USOParkourComponent::Server_StopGrab_Implementation()
{
	GetWorld()->GetTimerManager().ClearTimer(GrabTransitionTimerHandle);
	OwnerActor->SetActorRotation(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f));
	OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);

	bIsGrabbed = false;

	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetIsLedgeGrab(bIsGrabbed);
	}

	if (!OwnerActor->bUseControllerRotationYaw)
	{
		OwnerActor->bUseControllerRotationYaw = true;
	}
}

void USOParkourComponent::Server_Grab_Implementation(FVector GrabLocation, FRotator GrabRotation)
{
	OwnerActor->SetActorLocationAndRotation(GrabLocation, FRotator(0.0f, GrabRotation.Yaw, 0.0f));

	OwnerActor->GetCharacterMovement()->StopMovementImmediately();
	OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_None);

	bIsGrabbed = true;

	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(OwnerActor->GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetIsLedgeGrab(bIsGrabbed);
	}

	if (OwnerActor->bUseControllerRotationYaw)
	{
		OwnerActor->bUseControllerRotationYaw = false;
	}
}
