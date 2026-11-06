// SOPlayerCharacter.cpp

#include "Player/Character/SOPlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Controller/SOPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "Components/CapsuleComponent.h"


ASOPlayerCharacter::ASOPlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = false;

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CamereCopmonent"));
	//CameraComponent->SetupAttachment(RootComponent);
	CameraComponent->SetupAttachment(GetMesh(), TEXT("c_skull_02_x"));
	CameraComponent->SetRelativeLocation(FVector::ZeroVector);

	CameraComponent->bUsePawnControlRotation = true;
	bUseControllerRotationYaw = true;

	NormalSpeed = 300.0f;
	SpeedMulitplier = 1.5f;
	RunSpeed = NormalSpeed * SpeedMulitplier;
	GetCharacterMovement()->MaxWalkSpeed = NormalSpeed;

	CharacterState = ECurrentPlayerState::None;
	HeldActor = nullptr;
	bIsGrabbed = false;
}


void ASOPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	SetState(ECurrentPlayerState::Idle);
}

void ASOPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	// Called after local possession, including the remote client's ClientRestart.
	if (ASOPlayerController* PC = Cast<ASOPlayerController>(GetController()))
	{
		if (ULocalPlayer* LocalPlayer = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				if (InputMappingContext)
				{
					Subsystem->AddMappingContext(InputMappingContext, 0);
					UE_LOG(LogTemp, Display, TEXT("SO_PLAYER InputMappingReady Pawn=%s"), *GetName());
				}
			}
		}
	}

	UEnhancedInputComponent* EIC = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);

	EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleMoveInput);
	EIC->BindAction(MoveAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleStopMoveInput);

	EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleLookInput);

	EIC->BindAction(JumpAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleJumpInput);
	EIC->BindAction(JumpAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleJumpInput);

	EIC->BindAction(RunAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleRunInput);
	EIC->BindAction(RunAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleRunInput);

	EIC->BindAction(ActionAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleActionInput);
	EIC->BindAction(ActionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleStopActionInput);

	EIC->BindAction(PickupAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandlePickupInput);
}

void ASOPlayerCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	StopGrabTrace();
}

void ASOPlayerCharacter::SetState(ECurrentPlayerState Temp)
{
	CharacterState = Temp;
}

void ASOPlayerCharacter::HandleMoveInput(const FInputActionValue& InValue)
{
	if (!IsValid(Controller))
	{
		return;
	}
	if(bIsGrabbed)
	{
		if (InValue.Get<FVector2D>().X < 0.0f)
		{
			DetachLedge();
			return;
		}
	}

	if (CharacterState == ECurrentPlayerState::HoldingPipe)
	{
		UCharacterMovementComponent* MoveCom = GetCharacterMovement();
		//MoveCom->SetMovementMode(MOVE_Flying);
		
		//MoveCom->StopMovementImmediately();
		const FVector2D MovementVetor = InValue.Get<FVector2D>();
		ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>();
		if (IsValid(SOPS) && SOPS->GetbIsClimb())
		{
			if (!FMath::IsNearlyZero(MovementVetor.X))
			{
				SOPS->ChangeDrain(15.0f);
				AddMovementInput(GetActorUpVector(), MovementVetor.X);
			}
			if (!IsPipeInFront())
			{
				ExitPipe();
			}
		}
		else
		{
			GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			SetState(ECurrentPlayerState::Idle);
		}
	}
	else
	{
		const FVector2D MovementVetor = InValue.Get<FVector2D>();
		if (!FMath::IsNearlyZero(MovementVetor.X))
		{
			AddMovementInput(GetActorForwardVector(), MovementVetor.X);
		}
		if (!FMath::IsNearlyZero(MovementVetor.Y))
		{
			AddMovementInput(GetActorRightVector(), MovementVetor.Y);
		}

		SetState(ECurrentPlayerState::Wake);
	}
}

void ASOPlayerCharacter::HandleStopMoveInput(const FInputActionValue& InValue)
{
	if (CharacterState == ECurrentPlayerState::Wake)
	{
		SetState(ECurrentPlayerState::Idle);
	}
	if (CharacterState == ECurrentPlayerState::HoldingPipe)
	{
		ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>();
		if(IsValid(SOPS) && SOPS->GetbIsClimb())
		{
			SOPS->ChangeDrain(1.0f);
		}
		else
		{
			GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			CurrentPipe = nullptr;
			SetState(ECurrentPlayerState::Idle);
		}
	}
}

void ASOPlayerCharacter::HandleLookInput(const FInputActionValue& InValue)
{
	const FVector2D LookVector = InValue.Get<FVector2D>();
	AddControllerYawInput(LookVector.X);
	AddControllerPitchInput(LookVector.Y);
}

void ASOPlayerCharacter::HandleJumpInput(const FInputActionValue& InValue)
{
	if(InValue.Get<bool>())
	{
		if (bIsGrabbed)
		{
			DetachLedge();
			LaunchCharacter(FVector(0.0f, 0.0f, 550.f), false, true);
			return;
		}
		if (CharacterState == ECurrentPlayerState::HoldingPipe)
		{
			ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>();
			GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			SOPS->SetbIsClimb(false);
			SOPS->StartRegenStamina();
			SetState(ECurrentPlayerState::Idle);
		}
		else
		{
			SetState(ECurrentPlayerState::Jump);
			Jump();
			StartGrabTrace();
		}
	}
	else
	{
		if (CharacterState == ECurrentPlayerState::HoldingPipe)
		{
			return;
		}
		SetState(ECurrentPlayerState::Idle);
		StopJumping();
	}
}

void ASOPlayerCharacter::HandleRunInput(const FInputActionValue & InValue)
{
	if(ASOPlayerState* PS = GetPlayerState<ASOPlayerState>())
	{
		if (InValue.Get<bool>() && PS->GetbCanRun())
		{
			if (GetCharacterMovement())
			{
				GetCharacterMovement()->MaxWalkSpeed = RunSpeed;
				SetState(ECurrentPlayerState::Run);
				PS->StartDrain(20.0f);
			}
		}
		else
		{
			if (GetCharacterMovement())
			{
				GetCharacterMovement()->MaxWalkSpeed = NormalSpeed;
				SetState(ECurrentPlayerState::Wake);
				PS->StartRegenStamina();
			}
		}
	}
}

void ASOPlayerCharacter::HandleStopRunInput(const FInputActionValue& InValue)
{
	if (GetCharacterMovement())
	{
		GetCharacterMovement()->MaxWalkSpeed = NormalSpeed;
	}
}

void ASOPlayerCharacter::HandleActionInput(const FInputActionValue & InValue)
{
	const FVector Start = CameraComponent->GetComponentLocation();
	const FVector End = Start + CameraComponent->GetForwardVector() * 100.0f;

	//const FVector Start =GetActorLocation();
	//const FVector End = Start + GetActorForwardVector() * 100.0f;

	FHitResult HitReult;
	FCollisionQueryParams Params;

	Params.AddIgnoredActor(this);

	if (InValue.Get<bool>())
	{
		const bool bHit = GetWorld()->LineTraceSingleByChannel(HitReult, Start, End, ECC_Visibility, Params);
		DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Green : FColor::Red, false, 1.f, 0, 2.f);

		if (bHit)
		{
			if (HitReult.GetActor()->ActorHasTag(TEXT("Pipe")))
			{
				ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>();
				SOPS->SetbIsClimb(true);
				CurrentPipe = HitReult.GetActor();
				const float DesiredGap = 40.f;
				const FVector Loc = GetActorLocation();
				const float CurrentGap = FVector::Dist2D(HitReult.ImpactPoint, Loc);
				if (DesiredGap < CurrentGap)
				{
					const FVector OutDir = HitReult.ImpactNormal.GetSafeNormal2D();
					FVector TargetLoc = HitReult.ImpactPoint + OutDir * DesiredGap;
					TargetLoc.Y = Loc.Y;
					TargetLoc.Z = Loc.Z;
					SetActorLocation(TargetLoc, true);
				}
				if(SOPS->GetbCanRun())
				{
					SOPS->SetbIsClimb(true);
					UCharacterMovementComponent* MoveComp = GetCharacterMovement();
					StopJumping();
					MoveComp->StopMovementImmediately();
					MoveComp->SetMovementMode(MOVE_Flying);
					MoveComp->MaxFlySpeed = 25.0f;
					MoveComp->BrakingDecelerationFlying = 2048.0f;
					SetState(ECurrentPlayerState::HoldingPipe);
					SOPS->StartDrain(1.0f);
				}
			}
		}
	}
	else
	{
		if (CharacterState == ECurrentPlayerState::HoldingPipe)
		{
			return;
		}
	}
}

void ASOPlayerCharacter::HandleStopActionInput(const FInputActionValue& InValue)
{

}

void ASOPlayerCharacter::HandlePickupInput(const FInputActionValue & InValue)
{
	UE_LOG(LogTemp, Warning, TEXT("Pickup"));
}

void ASOPlayerCharacter::ExitPipe()
{
	if (ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>())
	{
		SOPS->SetbIsClimb(false);
		SOPS->StartRegenStamina();
	}

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->SetMovementMode(MOVE_Falling);
	
	LaunchCharacter(GetActorForwardVector() * 200.0f + FVector(0.0f, 0.0f, 300.f), true, true);
	CurrentPipe = nullptr;
	SetState(ECurrentPlayerState::Idle);
}

bool ASOPlayerCharacter::IsPipeInFront()
{
	const FName SockeName = TEXT("CheckPipe");
	if (!GetMesh()->DoesSocketExist(SockeName)) return true;

	const FVector PipeDir = (CurrentPipe->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	FVector Start = GetActorLocation();
	Start.Z = GetMesh()->GetSocketLocation(SockeName).Z;
	const FVector End = Start + PipeDir* 100.0f;

	FHitResult Hit;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(this);

	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params);
	DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Green : FColor::Red, false, 0.1f);

	return bHit && Hit.GetActor() && Hit.GetActor()->ActorHasTag(TEXT("Pipe"));
}

void ASOPlayerCharacter::StartGrabTrace()
{
	GetWorldTimerManager().ClearTimer(GrabTraceTimerHandle);
	GetWorldTimerManager().SetTimer(GrabTraceTimerHandle, this, &ASOPlayerCharacter::GrabTrace, 0.05f, true);
}

void ASOPlayerCharacter::StopGrabTrace()
{
	GetWorldTimerManager().ClearTimer(GrabTraceTimerHandle);
}

void ASOPlayerCharacter::GrabTrace()
{
	if (GetCharacterMovement()->Velocity.Z >= 0.0f)
	{
		return;
	}

	FVector ForwardVec = GetActorForwardVector();
	FVector ActorLoc = GetActorLocation();

	FVector StartLoc = ActorLoc + (ForwardVec * 45.0f) + FVector(0, 0, 110.0f);
	FVector EndLoc = StartLoc - FVector(0, 0, 60.0f);

	FCollisionShape TopBoxShape = FCollisionShape::MakeBox(FVector(25.0f, 5.0f, 3.0f));
	FHitResult  HitResult;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(this);

	bool bHit = GetWorld()->SweepSingleByChannel(HitResult, StartLoc, EndLoc, GetActorQuat(), ECC_Visibility, TopBoxShape, Params);
	FVector TopBoxExtents = FVector(25.f, 5.f, 1.f);
	FColor TopDebugColor = bHit ? FColor::Green : FColor::Red;
	float TopDebugTime = 2.0f;
	DrawDebugBox(GetWorld(), StartLoc, TopBoxExtents, GetActorQuat(), TopDebugColor, false, TopDebugTime, 0, 1.0f);
	if (bHit && HitResult.Distance > 0.0f)
	{
		float GrabZOffset = 10.0f;

		FVector WallStart = FVector(ActorLoc.X, ActorLoc.Y, HitResult.ImpactPoint.Z - GrabZOffset);
		FVector WallEnd = WallStart + (ForwardVec * 100.0f);
		
		FCollisionShape WallBoxShape = FCollisionShape::MakeBox(FVector(10.0f, 5.0f, 5.0f));
		FHitResult WallHit;
		bool bWallHit = GetWorld()->SweepSingleByChannel(WallHit, WallStart, WallEnd, GetActorQuat(), ECC_Visibility, WallBoxShape, Params);

		FColor WallDebugColor = bWallHit ? FColor::Cyan : FColor::Black;
		// 시작점에 박스 그리기
		DrawDebugBox(GetWorld(), WallStart, FVector(5.f, 5.f, 5.f), GetActorQuat(), WallDebugColor, false, 2.0f, 0, 1.0f);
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

			float GrabHeight = (Origin.Z + BoxExtent.Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - 5.0f;

			FVector GrabOffset = ForwardVec * 70.0f;
			TargetGrabLocation = FVector(WallHit.ImpactPoint.X - GrabOffset.X, WallHit.ImpactPoint.Y - GrabOffset.Y, GrabHeight);

			TargetGrabRotation = (WallHit.ImpactNormal * -1.0f).Rotation();

			GetCharacterMovement()->StopMovementImmediately();
			GetCharacterMovement()->SetMovementMode(MOVE_None);

			bIsGrabbed = true;

			StopGrabTrace();

			GetWorldTimerManager().SetTimer(GrabTransitionTimerHandle, this, &ASOPlayerCharacter::UpdateGrabTransition, 0.01f, true);
		}
	}
}

void ASOPlayerCharacter::UpdateGrabTransition()
{
	float DeltaTime = 0.01f;
	float InterpSpeed = 7.5f;

	FVector NewLoc = FMath::VInterpConstantTo(GetActorLocation(), TargetGrabLocation, DeltaTime, InterpSpeed);
	FRotator NewRot = FMath::RInterpConstantTo(GetActorRotation(), TargetGrabRotation, DeltaTime, InterpSpeed);

	SetActorLocationAndRotation(NewLoc, NewRot);

	if (GetActorLocation().Equals(TargetGrabLocation, 1.0f) && GetActorRotation().Equals(TargetGrabRotation, 1.0f))
	{
		GetWorldTimerManager().ClearTimer(GrabTraceTimerHandle);
	}
}

void ASOPlayerCharacter::DetachLedge()
{
	if (bIsGrabbed)
	{
		bIsGrabbed = false;

		GetCharacterMovement()->SetMovementMode(MOVE_Walking);

		GetWorldTimerManager().ClearTimer(GrabTransitionTimerHandle);

		StartGrabTrace();
	}
}

