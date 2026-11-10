// SOPlayerCharacter.cpp

#include "Player/Character/SOPlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Controller/SOPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "Components/CapsuleComponent.h"

#include "SOInventory/SOInventoryComponent.h"
#include "SOMaterial/SOMaterialInteractionComponent.h"


ASOPlayerCharacter::ASOPlayerCharacter()
{
	PrimaryActorTick.bCanEverTick = false;

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CamereCopmonent"));
	//CameraComponent->SetupAttachment(RootComponent);
	CameraComponent->SetupAttachment(GetMesh(), TEXT("c_skull_02_x"));
	CameraComponent->SetRelativeLocation(FVector::ZeroVector);

	CameraComponent->bUsePawnControlRotation = true;
	bUseControllerRotationYaw = true;

	ParkourComp = CreateDefaultSubobject<USOParkourComponent>(TEXT("ParkourComponent"));
	HoldingPipeComp = CreateDefaultSubobject<USOHoldingPipeComponent>(TEXT("HoldingPipeComponent"));
	InventoryComp = CreateDefaultSubobject<USOInventoryComponent>(TEXT("InventoryComponent"));
	MaterialInteractionComp = CreateDefaultSubobject<USOMaterialInteractionComponent>(TEXT("MaterialInteractionComponent"));

	// 자재 운반 기준점. SOMaterial.cpp의 GrabPointTag("GrabPoint")와 태그 이름이 같아야 한다.
	// 캡슐(루트)에 붙여 캐릭터 회전만 따라가고, 카메라 상하 회전에는 영향을 받지 않게 한다.
	// 기본 위치는 캡슐 중심에서 40cm 위(대략 가슴 높이). 앞쪽 거리는 자재 쪽 CarryForwardOffset이 더한다.
	GrabPointComp = CreateDefaultSubobject<USceneComponent>(TEXT("GrabPoint"));
	GrabPointComp->SetupAttachment(RootComponent);
	GrabPointComp->SetRelativeLocation(FVector(0.f, 0.f, 40.f));
	GrabPointComp->ComponentTags.Add(TEXT("GrabPoint"));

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

	EIC->BindAction(InventoryAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleInventoryInput);

	EIC->BindAction(InteractionAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleInteractionInput);
	EIC->BindAction(InteractionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleInteractionInput);
}

void ASOPlayerCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	ParkourComp->StopGrabTrace();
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
	if(ParkourComp->GetbIsGrabbed())
	{
		if (InValue.Get<FVector2D>().X < 0.0f)
		{
			ParkourComp->DetachLedge();
			return;
		}
	}

	if (CharacterState == ECurrentPlayerState::HoldingPipe)
	{
		const FVector2D MovementVetor = InValue.Get<FVector2D>();
		ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>();
		if (IsValid(SOPS) && SOPS->GetbIsClimb())
		{
			if (!FMath::IsNearlyZero(MovementVetor.X))
			{
				SOPS->ChangeDrain(15.0f);
				AddMovementInput(GetActorUpVector(), MovementVetor.X);
			}
			if (!HoldingPipeComp->IsPipeInFront() || !SOPS->GetbCanRun())
			{
				HoldingPipeComp->ExitPipe();
				SOPS->SetbIsClimb(false);
				SOPS->StartRegenStamina();
				SetState(ECurrentPlayerState::Idle);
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
			HoldingPipeComp->ExitPipe();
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
		if (ParkourComp->GetbIsGrabbed())
		{
			ParkourComp->DetachLedge();
			FVector Velocity = FVector(0.0f, 0.0f, 550.f);
			LaunchCharacter(Velocity, false, true);
			if (!HasAuthority())
			{
				Server_DoLauch(Velocity);
			}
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
			ParkourComp->StartGrabTrace();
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
	if (InValue.Get<bool>())
	{
		if(HoldingPipeComp->TryGrab())
		{
			if(!ParkourComp->GetbIsGrabbed())
			{
				ASOPlayerState* SOPS = GetPlayerState<ASOPlayerState>();
				if (SOPS->GetbCanRun())
				{
					SOPS->SetbIsClimb(true);
					StopJumping();
					//HoldingPipeComp->GrabPipe();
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
	if (!InventoryComp)
	{
		return;
	}

	InventoryComp->RequestPickup();
	InventoryComp->RequestEquipBackpack();
	
}

void ASOPlayerCharacter::HandleInventoryInput(const FInputActionValue& InValue)
{
	float Index = InValue.Get<bool>();
}

void ASOPlayerCharacter::HandleInteractionInput(const FInputActionValue& InValue)
{
	if (!MaterialInteractionComp)
	{
		return;
	}
	bool Check = InValue.Get<bool>();
	if (Check)
	{
		MaterialInteractionComp->RequestBeginJoinAuto();
		MaterialInteractionComp->RequestGrab();
	}
	else
	{
		MaterialInteractionComp->RequestCancelJoin();
		MaterialInteractionComp->RequestCompleteJoin();
	}
}

void ASOPlayerCharacter::Server_DoLauch_Implementation(FVector Velocity)
{
	LaunchCharacter(Velocity, false, true);
}




