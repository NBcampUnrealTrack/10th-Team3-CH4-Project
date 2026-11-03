// SOPlayerCharacter.cpp

#include "Player/Character/SOPlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Controller/SOPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "Player/State/SOPlayerState.h"


ASOPlayerCharacter::ASOPlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = false;

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CamereCopmonent"));
	CameraComponent->SetupAttachment(RootComponent);

	CameraComponent->bUsePawnControlRotation = true;

	NormalSpeed = 300.0f;
	SpeedMulitplier = 2.5f;
	RunSpeed = NormalSpeed * SpeedMulitplier;
	GetCharacterMovement()->MaxWalkSpeed = NormalSpeed;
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
}

void ASOPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* EIC = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);

	EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleMoveInput);
	EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleLookInput);

	EIC->BindAction(JumpAction, ETriggerEvent::Triggered, this, &ThisClass::Jump);
	EIC->BindAction(JumpAction, ETriggerEvent::Completed, this, &ThisClass::StopJumping);

	EIC->BindAction(RunAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleRunInput);
	EIC->BindAction(RunAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleRunInput);

	EIC->BindAction(ActionAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleActionInput);
	EIC->BindAction(ActionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleStopActionInput);

	EIC->BindAction(PickupAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandlePickupInput);
}

void ASOPlayerCharacter::HandleMoveInput(const FInputActionValue& InValue)
{
	if (!IsValid(Controller))
	{
		UE_LOG(LogTemp, Warning, TEXT("Controller is Invalid."));
		return;
	}

	const FVector2D MovementVetor = InValue.Get<FVector2D>();
	if (!FMath::IsNearlyZero(MovementVetor.X))
	{
		AddMovementInput(GetActorForwardVector(), MovementVetor.X);
		UE_LOG(LogTemp, Warning, TEXT("앞뒤 이동"));
	}
	if (!FMath::IsNearlyZero(MovementVetor.Y))
	{
		AddMovementInput(GetActorRightVector(), MovementVetor.Y);
		UE_LOG(LogTemp, Warning, TEXT("좌우 이동"));
	}

}

void ASOPlayerCharacter::HandleLookInput(const FInputActionValue& InValue)
{
	const FVector2D LookVector = InValue.Get<FVector2D>();
	AddControllerYawInput(LookVector.X);
	AddControllerPitchInput(LookVector.Y);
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
				PS->StartRunDrain();
			}
		}
		else
		{
			if (GetCharacterMovement())
			{
				GetCharacterMovement()->MaxWalkSpeed = NormalSpeed;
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
	if (InValue.Get<bool>())
	{

	}
	else
	{

	}
}

void ASOPlayerCharacter::HandleStopActionInput(const FInputActionValue& InValue)
{

}

void ASOPlayerCharacter::HandlePickupInput(const FInputActionValue & InValue)
{
	UE_LOG(LogTemp, Warning, TEXT("Pickup"));
}


