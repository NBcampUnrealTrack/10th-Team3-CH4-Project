// SOParkourComponent.cpp


#include "Player/Component/SOParkourComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Net/UnrealNetwork.h"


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
	if (!OwnerActor->IsLocallyControlled())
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
	if (!OwnerActor->IsLocallyControlled())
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
	if (OwnerActor->GetCharacterMovement()->Velocity.Z >= 0.0f)
	{
		return;
	}

	FVector ForwardVec = OwnerActor->GetActorForwardVector();
	FVector ActorLoc = OwnerActor->GetActorLocation();

	FVector StartLoc = ActorLoc + (ForwardVec * 30.0f) + FVector(0, 0, 100.0f);
	FVector EndLoc = StartLoc - FVector(0, 0, 50.0f);

	FCollisionShape TopBoxShape = FCollisionShape::MakeBox(FVector(25.0f, 5.0f, 3.0f));
	FHitResult  HitResult;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(OwnerActor);

	bool bHit = GetWorld()->SweepSingleByChannel(HitResult, StartLoc, EndLoc, OwnerActor->GetActorQuat(), ECC_Visibility, TopBoxShape, Params);
	FVector TopBoxExtents = FVector(25.f, 5.f, 1.f);
	FColor TopDebugColor = bHit ? FColor::Green : FColor::Red;
	float TopDebugTime = 2.0f;
	DrawDebugBox(GetWorld(), StartLoc, TopBoxExtents, OwnerActor->GetActorQuat(), TopDebugColor, false, TopDebugTime, 0, 1.0f);
	if (bHit && HitResult.Distance > 0.0f)
	{
		float GrabZOffset = 10.0f;

		FVector WallStart = FVector(ActorLoc.X, ActorLoc.Y, HitResult.ImpactPoint.Z - GrabZOffset);
		FVector WallEnd = WallStart + (ForwardVec * 100.0f);

		FCollisionShape WallBoxShape = FCollisionShape::MakeBox(FVector(10.0f, 5.0f, 5.0f));
		FHitResult WallHit;
		bool bWallHit = GetWorld()->SweepSingleByChannel(WallHit, WallStart, WallEnd, OwnerActor->GetActorQuat(), ECC_Visibility, WallBoxShape, Params);

		FColor WallDebugColor = bWallHit ? FColor::Cyan : FColor::Black;
		// 시작점에 박스 그리기
		DrawDebugBox(GetWorld(), WallStart, FVector(5.f, 5.f, 5.f), OwnerActor->GetActorQuat(), WallDebugColor, false, 2.0f, 0, 1.0f);
		// 날아간 궤적 그리기
		FVector WallLineEnd = bWallHit ? WallHit.Location : WallEnd;
		DrawDebugLine(GetWorld(), WallStart, WallLineEnd, WallDebugColor, false, 2.0f, 0, 1.0f);

		if (bWallHit)
		{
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

			TargetGrabRotation = (WallHit.ImpactNormal * -1.0f).Rotation();

			OwnerActor->GetCharacterMovement()->StopMovementImmediately();
			OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_None);

			bIsGrabbed = true;

			StopGrabTrace();
			if(!OwnerActor->HasAuthority())
			{
				Server_Grab(TargetGrabLocation, TargetGrabRotation);
			}

			World->GetTimerManager().SetTimer(GrabTransitionTimerHandle, this, &USOParkourComponent::UpdateGrabTransition, 0.01f, true);
		}
	}
	UpdateHandIKLocation();
}

void USOParkourComponent::UpdateGrabTransition()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	float DeltaTime = 0.01f;
	float InterpSpeed = 7.5f;

	FVector NewLoc = FMath::VInterpConstantTo(OwnerActor->GetActorLocation(), TargetGrabLocation, DeltaTime, InterpSpeed);
	FRotator NewRot = FMath::RInterpConstantTo(OwnerActor->GetActorRotation(), TargetGrabRotation, DeltaTime, InterpSpeed);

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

		OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);

		World->GetTimerManager().ClearTimer(GrabTransitionTimerHandle);

		if (!OwnerActor->HasAuthority())
		{
			Server_StopGrab();
		}

		StartGrabTrace();
	}
}

void USOParkourComponent::OnRep_InGrabbed()
{
	if (bIsGrabbed)
	{
		OwnerActor->GetCharacterMovement()->StopMovementImmediately();
		OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_None);
	}
	else
	{
		OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	}
}

void USOParkourComponent::UpdateHandIKLocation()
{
	if (!IsValid(OwnerActor)) return;
	
	USkeletalMeshComponent* PlayerMesh = OwnerActor->GetMesh();
	UCapsuleComponent* PlayerCapsule = OwnerActor->GetCapsuleComponent();

	if (!IsValid(PlayerMesh) && !IsValid(PlayerCapsule)) 
	{
		UE_LOG(LogTemp, Warning, TEXT("fuck"));
		return;
	}

	TArray<AActor*> ActorToIgnore;
	ActorToIgnore.Add(OwnerActor);

	bool bFoundWall = false;
	FHitResult HitResult;

	const FVector BaseSocketLocation = PlayerMesh->GetSocketLocation(FName("hand_l"));
	const FRotator CapsuleRotation = PlayerCapsule->GetComponentRotation();

	for (int8 Index = 0; Index <= 4; ++Index)
	{
		const float RightOffset = (Index * 3.0f) + 10.0f;
		const FVector RightShiftedLoc = MoveVectorByAxis(BaseSocketLocation, CapsuleRotation, EAxis::Y, RightOffset);

		const FVector TraceStart = MoveVectorByAxis(RightShiftedLoc, CapsuleRotation, EAxis::X, -50.0f);
		const FVector TraceEnd = MoveVectorByAxis(RightShiftedLoc, CapsuleRotation, EAxis::X, 70.0f);

		FHitResult OutHit;

		const bool bHit = UKismetSystemLibrary::SphereTraceSingle(GetWorld(), TraceStart, TraceEnd, 5.0f, UEngineTypes::ConvertToTraceType(ECC_Visibility), false, ActorToIgnore, EDrawDebugTrace::ForOneFrame, OutHit, true);
		if (bHit && !OutHit.bStartPenetrating && OutHit.bBlockingHit)
		{
			HitResult = OutHit;
			bFoundWall = true;
			break;
		}
	}
	if (!bFoundWall) return;

	const FRotator WallRotationLocal = (-HitResult.ImpactNormal).Rotation();

	for (int8 Index = 0; Index <= 5; ++Index)
	{
		FVector ForwardPoint = MoveVectorByAxis(HitResult.ImpactPoint, WallRotationLocal, EAxis::X, 2.0f);

		const float UpwardOffset = Index * 10.0f;
		const FVector TopStart = MoveVectorByAxis(ForwardPoint, WallRotationLocal, EAxis::Z, UpwardOffset);

		const FVector BottomEnd = MoveVectorByAxis(TopStart, WallRotationLocal, EAxis::Z, -75.0f);

		FHitResult OutHandHit;
		const bool bEdgeHit = UKismetSystemLibrary::SphereTraceSingle(GetWorld(), TopStart, BottomEnd, 5.0f, UEngineTypes::ConvertToTraceType(ECC_Visibility), false, ActorToIgnore, EDrawDebugTrace::ForOneFrame, OutHandHit, true);

		if (bEdgeHit && !OutHandHit.bStartPenetrating && OutHandHit.bBlockingHit)
		{
			FVector AdjustedLocation = MoveVectorByAxis(OutHandHit.ImpactPoint, WallRotationLocal, EAxis::Z, -7.0f);
			LeftHandIKLocation = MoveVectorByAxis(AdjustedLocation, WallRotationLocal, EAxis::X, -5.0f);

			break;
		}
	}
	DrawDebugSphere(GetWorld(), LeftHandIKLocation, 4.0f, 12, FColor::Magenta, false, 2.0f);
}

FVector USOParkourComponent::MoveVectorByAxis(const FVector& Origin, const FRotator& Rotation, EAxis::Type Axis, float Distance) const
{
	const FVector Direction = FRotationMatrix(Rotation).GetScaledAxis(Axis);
	return Origin + (Direction * Distance);
}

void USOParkourComponent::Server_StopGrab_Implementation()
{
	OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);

	bIsGrabbed = false;
}

void USOParkourComponent::Server_Grab_Implementation(FVector GrabLocation, FRotator GrabRotation)
{
	OwnerActor->SetActorLocationAndRotation(GrabLocation, GrabRotation);

	OwnerActor->GetCharacterMovement()->StopMovementImmediately();
	OwnerActor->GetCharacterMovement()->SetMovementMode(MOVE_None);

	bIsGrabbed = true;
}
