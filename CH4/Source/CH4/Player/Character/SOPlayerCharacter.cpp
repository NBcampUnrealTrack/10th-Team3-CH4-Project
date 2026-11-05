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

}


void ASOPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	
	if (IsLocallyControlled() == true)
	{
		ASOPlayerController* PC = Cast<ASOPlayerController>(GetController());
		checkf(IsValid(PC) == true, TEXT("PlayerController is Invalid."));

		UEnhancedInputLocalPlayerSubsystem* EILPS = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer());
		checkf(IsValid(EILPS) == true, TEXT("EnhancedInputLocalPlayerSubsystem is invalid."));

		EILPS->AddMappingContext(InputMappingContext, 0);
	}

	SetState(ECurrentPlayerState::Idle);
}

void ASOPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EIC = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);

	EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleMoveInput);
	EIC->BindAction(MoveAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleStopMoveInput);

	EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleLookInput);

	EIC->BindAction(JumpAction, ETriggerEvent::Triggered, this, &ThisClass::HandleJumpInput);
	EIC->BindAction(JumpAction, ETriggerEvent::Completed, this, &ThisClass::HandleJumpInput);

	EIC->BindAction(RunAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleRunInput);
	EIC->BindAction(RunAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleRunInput);

	EIC->BindAction(ActionAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleActionInput);
	EIC->BindAction(ActionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleStopActionInput);

	EIC->BindAction(PickupAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandlePickupInput);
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
	if (CharacterState == ECurrentPlayerState::HoldingPipe)
	{
		UCharacterMovementComponent* MoveCom = GetCharacterMovement();
		//MoveCom->SetMovementMode(MOVE_Flying);
		MoveCom->MaxFlySpeed = 25.0f;
		MoveCom->BrakingDecelerationFlying = 2048.0f;
		//MoveCom->StopMovementImmediately();
		const FVector2D MovementVetor = InValue.Get<FVector2D>();
		ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>();
		if (IsValid(SOPS) && SOPS->GetbIsClimb())
		{
			if (!FMath::IsNearlyZero(MovementVetor.X))
			{
				SOPS->ChangeDrain(30.0f);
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
		}
		Jump();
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

