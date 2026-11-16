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
#include "Player/Component/SOExtendHandComponent.h"
#include "Player/Component/SOBondGunComponent.h"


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
	ExtendHandComponent = CreateDefaultSubobject<USOExtendHandComponent>(TEXT("ExtendHandComponent"));

	// 자재 운반 기준점. SOMaterial.cpp의 GrabPointTag("GrabPoint")와 태그 이름이 같아야 한다.
	// 캡슐(루트)에 붙여 캐릭터 회전만 따라가고, 카메라 상하 회전에는 영향을 받지 않게 한다.
	// 기본 위치는 캡슐 중심에서 40cm 위(대략 가슴 높이). 앞쪽 거리는 자재 쪽 CarryForwardOffset이 더한다.
	GrabPointComp = CreateDefaultSubobject<USceneComponent>(TEXT("GrabPoint"));
	GrabPointComp->SetupAttachment(RootComponent);
	GrabPointComp->SetRelativeLocation(FVector(0.f, 0.f, 40.f));
	GrabPointComp->ComponentTags.Add(TEXT("GrabPoint"));

	BondGunComp = CreateDefaultSubobject<USOBondGunComponent>(TEXT("BondGunComponent"));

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
	EIC->BindAction(RightActionAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleRightActionInput);
	EIC->BindAction(RightActionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleRightActionInput);

	EIC->BindAction(PickupAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandlePickupInput);

	EIC->BindAction(InventoryAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleInventoryInput);

	EIC->BindAction(InteractionAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleInteractionInput);
	EIC->BindAction(InteractionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleInteractionInput);

	// 판자 지지/회전. BP에서 액션을 지정하지 않았으면 바인딩하지 않는다.
	if (SupportAction)
	{
		EIC->BindAction(SupportAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleSupportInput);
	}
	if (CarryRotateAction)
	{
		EIC->BindAction(CarryRotateAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleCarryRotateInput);
		EIC->BindAction(CarryRotateAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleCarryRotateInput);
	}
	if (CarryDistanceAction)
	{
		EIC->BindAction(CarryDistanceAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleCarryDistanceInput);
	}

	// 슬롯 선택 키: 배열 순서를 슬롯 번호로 넘긴다
	for (int32 SlotIndex = 0; SlotIndex < EquipSlotActions.Num(); ++SlotIndex)
	{
		if (EquipSlotActions[SlotIndex])
		{
			EIC->BindAction(EquipSlotActions[SlotIndex], ETriggerEvent::Started, this,
				&ASOPlayerCharacter::HandleEquipSlotInput, SlotIndex);
		}
	}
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

void ASOPlayerCharacter::CancelHeldInteractionInput()
{
	bBondSprayHeld = false;
	bInteractionStartedJoin = false;
	bCarryRotateHeld = false;
	if (BondGunComp)
	{
		BondGunComp->RequestSpray(false);
	}
	if (MaterialInteractionComp)
	{
		MaterialInteractionComp->RequestCancelJoin();
	}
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

	// Alt를 누른 채 판자를 들고 있으면 마우스 입력을 판자 회전으로 쓰고 카메라는 고정한다.
	// HandleCarryLookInput은 들고 있는 판자가 없거나 회전 키가 아니면 false를 돌려준다.
	// 좌우(X)는 무시하고 위아래(Y)만 판자 기울기로 보낸다
	if (bCarryRotateHeld && MaterialInteractionComp &&
		MaterialInteractionComp->HandleCarryLookInput(0.f, bInvertCarryPitch ? -LookVector.Y : LookVector.Y, true))
	{
		return;
	}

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
			FVector Velocity = FVector(0.0f, 0.0f, 600.f);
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
			HoldingPipeComp->ExitPipe();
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
				SetSprint(true);
				SetState(ECurrentPlayerState::Run);
				CurrentAnimSpeed = AnimSpeed;
				Server_GetAnimSpeed(AnimSpeed);

				PS->StartDrain(20.0f);
			}
		}
		else
		{
			if (GetCharacterMovement())
			{
				SetSprint(false);
				SetState(ECurrentPlayerState::Wake);
				CurrentAnimSpeed = 0;
				Server_GetAnimSpeed(0);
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
	// 본드건을 들고 있으면 좌클릭은 등반 대신 본드 분사
	if (BondGunComp && BondGunComp->IsEquipped())
	{
		if (InValue.Get<bool>() && !bBondSprayHeld)
		{
			bBondSprayHeld = true;
			BondGunComp->RequestSpray(true);
		}
		return;
	}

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

void ASOPlayerCharacter::HandleRightActionInput(const FInputActionValue& InValue)
{
	if (InValue.Get<bool>())
	{
		ExtendHandComponent->TryPlayerGrab();
	}
	else
	{
		ExtendHandComponent->SetbIsGrabbing(true);
	}
}

void ASOPlayerCharacter::HandleStopActionInput(const FInputActionValue& InValue)
{
	// 좌클릭을 떼면 본드 분사 중지
	if (bBondSprayHeld)
	{
		bBondSprayHeld = false;
		if (BondGunComp)
		{
			BondGunComp->RequestSpray(false);
		}
	}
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
	// E 한 키로 판자 조작 (토글 방식)
	//  - 들고 있으면: 놓기
	//  - 지지 중이면: 길게 눌러 접합 (다시 들려면 R로 지지 해제)
	//  - 그 외: 조준한 판자를 잡고, 잡을 판자가 없으면 근처 판자 끝에 접합 시도
	// 떼면: 이번 입력이 접합을 시작했을 때만 완료 요청. 너무 빨리 떼면 서버가 TooEarly로 거절하고 정리한다.
	if (InValue.Get<bool>())
	{
		bInteractionStartedJoin = false;

		if (MaterialInteractionComp->GetCarriedMaterial())
		{
			MaterialInteractionComp->RequestRelease();
			return;
		}

		// 손이 하나라서, 판자를 잡으려 할 때 본드건은 먼저 내려놓는다 (INDEX_NONE 슬롯 = 해제)
		if (BondGunComp && BondGunComp->IsEquipped() && !MaterialInteractionComp->IsSupporting())
		{
			BondGunComp->RequestToggleEquipSlot(INDEX_NONE);
		}

		if (MaterialInteractionComp->IsSupporting() || !MaterialInteractionComp->TryRequestGrab())
		{
			MaterialInteractionComp->RequestBeginJoinAuto();
			bInteractionStartedJoin = true;
		}
	}
	else if (bInteractionStartedJoin)
	{
		bInteractionStartedJoin = false;
		MaterialInteractionComp->RequestCompleteJoin();
	}
}

void ASOPlayerCharacter::HandleSupportInput(const FInputActionValue& InValue)
{
	// R: 들고 있으면 지지(고정), 지지 중이면 해제하고 다시 들기. 판단은 서버(Server_ToggleSupport)가 한다.
	if (MaterialInteractionComp && InValue.Get<bool>())
	{
		MaterialInteractionComp->RequestToggleSupport();
	}
}

void ASOPlayerCharacter::HandleCarryRotateInput(const FInputActionValue& InValue)
{
	// Alt를 누르고 있는 동안만 true. 실제 회전은 HandleLookInput에서 처리한다.
	bCarryRotateHeld = InValue.Get<bool>();
}

void ASOPlayerCharacter::HandleEquipSlotInput(int32 SlotIndex)
{
	// 슬롯 키: 본드가 든 슬롯이면 본드건 장착/해제. 판단은 서버(USOBondGunComponent)가 한다
	if (BondGunComp)
	{
		BondGunComp->RequestToggleEquipSlot(SlotIndex);
	}
}

void ASOPlayerCharacter::HandleCarryDistanceInput(const FInputActionValue& InValue)
{
	// 휠 값(±1)에 한 칸 거리를 곱해 서버에 요청. 들고 있지 않으면 컴포넌트가 무시한다
	if (MaterialInteractionComp)
	{
		MaterialInteractionComp->RequestAdjustCarryDistance(InValue.Get<float>() * CarryDistanceStep);
	}
}

void ASOPlayerCharacter::Server_DoLauch_Implementation(FVector Velocity)
{
	LaunchCharacter(Velocity, false, true);
}

void ASOPlayerCharacter::SetSprint(bool Temp)
{
	ApplySprint(Temp);

	if (!HasAuthority())
	{
		Server_SetSprint(Temp);
	}
}

void ASOPlayerCharacter::ApplySprint(bool Temp)
{
	GetCharacterMovement()->MaxWalkSpeed = Temp ? RunSpeed : NormalSpeed;
}

void ASOPlayerCharacter::Server_GetAnimSpeed_Implementation(float Temp)
{
	CurrentAnimSpeed = Temp;
}

void ASOPlayerCharacter::Server_SetSprint_Implementation(bool Temp)
{
	ApplySprint(Temp);
}

