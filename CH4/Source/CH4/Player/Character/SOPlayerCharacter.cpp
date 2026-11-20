// SOPlayerCharacter.cpp

#include "Player/Character/SOPlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Controller/SOPlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/CapsuleComponent.h"
#include "Net/UnrealNetwork.h"

#include "SOInventory/SOInventoryComponent.h"
#include "SOMaterial/SOMaterialInteractionComponent.h"
#include "Player/Component/SOExtendHandComponent.h"
#include "Player/Component/SOBondGunComponent.h"
#include "Player/Component/SONailGunComponent.h"
#include "Player/Component/SOCharacterMovementComponent.h"
#include "Player/Animation/SOAnimInstance.h"
#include "UI/SOHUDWidget.h"

// 혼자 PIE 두 창으로 테스트할 때: 1이면 좌클릭이 받치기 토글 (누르면 받치고, 다시 누르면 다시 든다)
static TAutoConsoleVariable<bool> CVarSupportToggle(
	TEXT("so.SupportToggle"),
	false,
	TEXT("1: left click toggles plank support instead of hold (for solo multi-window testing)."),
	ECVF_Cheat);


ASOPlayerCharacter::ASOPlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<USOCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = false;

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("CamereCopmonent"));
	//CameraComponent->SetupAttachment(RootComponent);
	CameraComponent->SetupAttachment(GetMesh(), TEXT("c_skull_02_x"));
	CameraComponent->SetRelativeLocation(FVector::ZeroVector);

	CameraComponent->bUsePawnControlRotation = true;
	bUseControllerRotationYaw = true;

	// 우클릭 + Q/E 판자 좌우 회전. 기본 매핑(IMC_PlayerController)은 건드리지 않고 회전 중에만 따로 켠다
	static ConstructorHelpers::FObjectFinder<UInputAction> CarryYawFinder(
		TEXT("/Game/Stick_On/Input/InputAction/IA_CarryYaw.IA_CarryYaw"));
	if (CarryYawFinder.Succeeded())
	{
		CarryYawAction = CarryYawFinder.Object;
	}
	static ConstructorHelpers::FObjectFinder<UInputMappingContext> CarryRotateImcFinder(
		TEXT("/Game/Stick_On/Input/IMC_CarryRotate.IMC_CarryRotate"));
	if (CarryRotateImcFinder.Succeeded())
	{
		CarryRotateMappingContext = CarryRotateImcFinder.Object;
	}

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
	NailGunComp = CreateDefaultSubobject<USONailGunComponent>(TEXT("NailGunComponent"));

	ShadowMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("ShadowMesh"));
	ShadowMesh->SetupAttachment(GetMesh());
	ShadowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShadowMesh->SetRenderInMainPass(false);   // 화면에는 안 그림
	ShadowMesh->SetRenderInDepthPass(false);
	ShadowMesh->CastShadow = true;            // 그림자만 드리움
	ShadowMesh->bCastDynamicShadow = true;
	ShadowMesh->SetVisibility(false);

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

	// 손으로 지지(판자를 든 채 좌클릭 길게): 지지 시작/종료를 받아 스태미나 소모·이동 잠금을 처리
	// (서버·클라 모두 알림이 오지만 소유자만 처리)
	if (MaterialInteractionComp)
	{
		MaterialInteractionComp->OnSupportChanged.AddUniqueDynamic(this, &ASOPlayerCharacter::HandleSupportChanged);
	}
	if(IsLocallyControlled())
	{
		if (GetMesh())
		{
			USkeletalMeshComponent* Body = GetMesh();
			Body->HideBoneByName(FName("head_x"), EPhysBodyOp::PBO_None);
			Body->SetCastShadow(false);

			ShadowMesh->SetSkeletalMeshAsset(Body->GetSkeletalMeshAsset());
			ShadowMesh->SetAnimInstanceClass(Body->GetAnimClass());
			ShadowMesh->SetVisibility(true);
		}
	}
}

#pragma region Support
// 손으로 지지: 판자를 든 채 좌클릭을 누르고 있으면 그 자리에 받친다 (다른 플레이어가 밟을 수 있음)
bool ASOPlayerCharacter::IsSupportingMaterial() const
{
	return MaterialInteractionComp && MaterialInteractionComp->IsSupporting();
}

void ASOPlayerCharacter::HandleSupportChanged(bool bIsSupporting)
{
	// 스태미나는 각 플레이어 PC(소유자)에서 계산되므로 소유자만 처리한다
	if (!IsLocallyControlled())
	{
		return;
	}

	ASOPlayerState* PS = GetPlayerState<ASOPlayerState>();
	FTimerManager& Timers = GetWorldTimerManager();

	if (bIsSupporting)
	{
		// 잡는 순간 멈춘다. 이후에는 HandleMoveInput / HandleJumpInput이 입력을 막는다
		GetCharacterMovement()->StopMovementImmediately();

		if (PS)
		{
			PS->SetbIsSupporting(true);
			// ChangeDrain은 회복 타이머를 멈추지 않으므로 StartDrain으로 먼저 회복을 끈다 (안 그러면 소모·회복이 같이 돈다)
			PS->StartDrain(SupportStaminaDrainPerSec);
			PS->ChangeDrain(SupportStaminaDrainPerSec);
		}
		Timers.SetTimer(SupportStaminaTimer, this, &ASOPlayerCharacter::CheckSupportStamina, 0.1f, true);
	}
	else
	{
		Timers.ClearTimer(SupportStaminaTimer);
		if (PS)
		{
			PS->SetbIsSupporting(false);
			PS->StartRegenStamina();
		}
	}
}

void ASOPlayerCharacter::CheckSupportStamina()
{
	ASOPlayerState* PS = GetPlayerState<ASOPlayerState>();
	if (!PS || !IsSupportingMaterial())
	{
		GetWorldTimerManager().ClearTimer(SupportStaminaTimer);
		return;
	}

	// 스태미나가 다 떨어지면 손을 놓친다 (판자는 고정점이 없으면 떨어짐)
	if (PS->GetCurrentStamina() <= 0.f)
	{
		GetWorldTimerManager().ClearTimer(SupportStaminaTimer);
		MaterialInteractionComp->RequestReleaseSupport();
		return;
	}

	// 달리기 키를 뗄 때 등 다른 코드가 회복을 켜도 지지 중에는 소모만 돌게 유지
	// StartDrain: 회복 타이머를 끈다 / ChangeDrain: 소모 속도를 지지 값으로 맞춘다 (같은 값이면 아무것도 안 함)
	PS->StartDrain(SupportStaminaDrainPerSec);
	PS->ChangeDrain(SupportStaminaDrainPerSec);
}
#pragma endregion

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
	// 좌클릭을 뗄 때: 본드 분사 중지, 받치기 끝내기 등 (병합 때 빠졌던 바인딩 복구)
	EIC->BindAction(ActionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleStopActionInput);

	// 우클릭: 판자를 들고 있으면 판자 회전(CarryRotateAction), 아니면 손잡아주기(RightActionAction)
	if (RightActionAction)
	{
		EIC->BindAction(RightActionAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleRightActionInput);
		EIC->BindAction(RightActionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleRightActionInput);
	}

	EIC->BindAction(PickupAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandlePickupInput);

	EIC->BindAction(InventoryAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleInventoryInput);

	EIC->BindAction(InteractionAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleInteractionInput);
	EIC->BindAction(InteractionAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleInteractionInput);

	// 판자 회전·거리. BP에서 액션을 지정하지 않았으면 바인딩하지 않는다. (받치기는 좌클릭 ActionAction에서 처리)
	if (CarryRotateAction)
	{
		EIC->BindAction(CarryRotateAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleCarryRotateInput);
		EIC->BindAction(CarryRotateAction, ETriggerEvent::Completed, this, &ASOPlayerCharacter::HandleCarryRotateInput);
	}
	if (CarryDistanceAction)
	{
		EIC->BindAction(CarryDistanceAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleCarryDistanceInput);
	}
	if (CarryYawAction)
	{
		EIC->BindAction(CarryYawAction, ETriggerEvent::Triggered, this, &ASOPlayerCharacter::HandleCarryYawInput);
	}

	if (DropAction)
	{
		EIC->BindAction(DropAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleDropInput);
	}
	if (BackpackAction)
	{
		EIC->BindAction(BackpackAction, ETriggerEvent::Started, this, &ASOPlayerCharacter::HandleBackpackInput);
	}

	// 손 슬롯 키 1~5: 배열 순서(= ESOHandSlot 값)를 넘긴다
	for (int32 KeyIndex = 0; KeyIndex < EquipSlotActions.Num(); ++KeyIndex)
	{
		if (EquipSlotActions[KeyIndex])
		{
			EIC->BindAction(EquipSlotActions[KeyIndex], ETriggerEvent::Started, this,
				&ASOPlayerCharacter::HandleEquipSlotInput, KeyIndex);
		}
	}
}

void ASOPlayerCharacter::GetLifetimeReplicatedProps(TArray<class FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ASOPlayerCharacter, CurrentAnimSpeed);
	DOREPLIFETIME_CONDITION(ASOPlayerCharacter, bHasSomething, COND_SkipOwner);
}

void ASOPlayerCharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	USkeletalMeshComponent* CharMesh = GetMesh();
	if (!CharMesh || FirstPersonHiddenBone.IsNone() || CharMesh->GetBoneIndex(FirstPersonHiddenBone) == INDEX_NONE)
	{
		return;
	}
	// 그리기만 숨기고 뼈 위치는 그대로라 머리 소켓에 붙은 카메라는 영향을 받지 않는다
	if (IsLocallyControlled())
	{
		CharMesh->HideBoneByName(FirstPersonHiddenBone, PBO_None);
	}
	else if (CharMesh->IsBoneHiddenByName(FirstPersonHiddenBone))
	{
		CharMesh->UnHideBoneByName(FirstPersonHiddenBone);
	}
}

void ASOPlayerCharacter::Landed(const FHitResult& Hit)
{
	// Controller yaw does not clear pitch/roll left by a traversal or a correction.
	SetActorRotation(FRotator(0.0f, GetActorRotation().Yaw, 0.0f));
	Super::Landed(Hit);

	ParkourComp->StopGrabTrace();
}

void ASOPlayerCharacter::SetState(ECurrentPlayerState Temp)
{
	CharacterState = Temp;
}

void ASOPlayerCharacter::CancelHeldInteractionInput()
{
	// 눌린 채로 남은 입력을 모두 뗀 것으로 처리한다 (본드 분사·받치기·해체·판자 회전·접합)
	if (bBondSprayHeld && BondGunComp)
	{
		BondGunComp->RequestSpray(false);
	}
	bBondSprayHeld = false;
	bItemUseHeld = false;
	bNailFireHeld = false;

	if (ExtendHandComponent)
	{
		ExtendHandComponent->SetPullHeld(false);
	}

	if (MaterialInteractionComp)
	{
		if (bSupportHeld)
		{
			MaterialInteractionComp->RequestSetSupportHeld(false);
		}
		if (bDismantleHeld)
		{
			MaterialInteractionComp->RequestCancelDismantle();
		}
		MaterialInteractionComp->RequestCancelJoin();
	}
	bSupportHeld = false;
	bDismantleHeld = false;

	bCarryRotateHeld = false;
	GetWorldTimerManager().ClearTimer(CarryRotateSyncTimer);
	SetCarryRotateMappingActive(false);
}

void ASOPlayerCharacter::HandleMoveInput(const FInputActionValue& InValue)
{
	if (!IsValid(Controller))
	{
		return;
	}
	// 판자를 손으로 받치고(지지) 있는 동안은 이동 불가. 시점(마우스)만 움직일 수 있다
	if (IsSupportingMaterial())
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
				AddMovementInput(FVector::UpVector, MovementVetor.X);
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

	// 배낭 패널이 열려 있으면 시점을 돌리지 않는다 (슬롯을 끌 때 마우스 버튼을 누르고 있어도 카메라 고정)
	if (const ASOPlayerController* PC = Cast<ASOPlayerController>(Controller))
	{
		if (PC->IsBackpackPanelOpen())
		{
			return;
		}
	}

	// 우클릭을 누른 채 판자를 들고 있으면 마우스 입력을 판자 기울이기로 쓰고 카메라는 고정한다.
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
	// 판자를 손으로 받치고(지지) 있는 동안은 점프 불가
	if (IsSupportingMaterial())
	{
		return;
	}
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
			// 턱 잡기(등반)는 빈손일 때만
			if (HandSlot == ESOHandSlot::Empty)
			{
				ParkourComp->StartGrabTrace();
			}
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
	// 배낭 패널이 열려 있으면 좌클릭은 UI(슬롯 끌기)용이라 게임 동작은 하지 않는다
	if (const ASOPlayerController* PC = Cast<ASOPlayerController>(Controller))
	{
		if (PC->IsBackpackPanelOpen())
		{
			return;
		}
	}

	// 좌클릭은 손에 든 것에 따라 다르다
	switch (HandSlot)
	{
	case ESOHandSlot::BondGun:
		// 본드건: 누르고 있는 동안 폼 분사
		if (BondGunComp && InValue.Get<bool>() && !bBondSprayHeld)
		{
			bBondSprayHeld = true;
			BondGunComp->RequestSpray(true);
		}
		return;

	case ESOHandSlot::NailGun:
		// 네일건: 누를 때 한 발 (Triggered가 매 프레임 오므로 누른 순간만. 연사 간격은 서버가 제한)
		if (NailGunComp && InValue.Get<bool>() && !bNailFireHeld)
		{
			bNailFireHeld = true;
			NailGunComp->RequestFire();
		}
		return;

	case ESOHandSlot::Item0:
	case ESOHandSlot::Item1:
		// 아이템: 누를 때 한 번 사용 (Triggered가 매 프레임 오므로 누른 순간만 처리)
		if (InValue.Get<bool>() && !bItemUseHeld)
		{
			bItemUseHeld = true;
			UseHeldItem();
		}
		return;

	case ESOHandSlot::Empty:
	default:
		break;
	}

	// 빈손으로 판자를 들고 있거나 받치는 중: 누르고 있는 동안 그 자리에 받친다 (떼면 다시 든다)
	if (MaterialInteractionComp && (MaterialInteractionComp->GetCarriedMaterial() || MaterialInteractionComp->IsSupporting()))
	{
		if (InValue.Get<bool>() && !bSupportHeld)
		{
			bSupportHeld = true;
			if (CVarSupportToggle.GetValueOnGameThread())
			{
				// 테스트용 토글: 누를 때마다 받치기 ↔ 다시 들기
				MaterialInteractionComp->RequestSetSupportHeld(!MaterialInteractionComp->IsSupporting());
			}
			else if (MaterialInteractionComp->GetCarriedMaterial())
			{
				MaterialInteractionComp->RequestSetSupportHeld(true);
			}
		}
		return;
	}

	// 빈손: 등반 (파이프 잡기)
	if (InValue.Get<bool>())
	{
		if(!ParkourComp->GetbIsGrabbed()&&HoldingPipeComp->TryGrab())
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
	if (!ExtendHandComponent)
	{
		return;
	}

	if (InValue.Get<bool>())
	{
		// 손잡아주기는 빈손(키 1)일 때만. 판자를 들고(받치고) 있으면 우클릭은 판자 회전이다
		const bool bHandBusy = MaterialInteractionComp &&
			(MaterialInteractionComp->GetCarriedMaterial() || MaterialInteractionComp->IsSupporting());
		if (HandSlot != ESOHandSlot::Empty || bHandBusy)
		{
			ExtendHandComponent->SetPullHeld(false);
			return;
		}
		// 서로 바라보며 둘 다 누르고 있으면 서버가 아래 플레이어를 위로 끌어올린다
		ExtendHandComponent->SetPullHeld(true);
	}
	else
	{
		ExtendHandComponent->SetPullHeld(false);
	}
}

void ASOPlayerCharacter::HandleStopActionInput(const FInputActionValue& InValue)
{
	bItemUseHeld = false;
	bNailFireHeld = false;

	// 좌클릭을 떼면 받치기를 끝내고 다시 든다 (위에 사람이 있거나 고정됐으면 손만 놓는다)
	if (bSupportHeld)
	{
		bSupportHeld = false;
		// 토글 모드(so.SupportToggle 1)에서는 떼도 그대로 받친다 (창을 바꿔 포커스를 잃어도 유지)
		if (MaterialInteractionComp && !CVarSupportToggle.GetValueOnGameThread())
		{
			MaterialInteractionComp->RequestSetSupportHeld(false);
		}
	}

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
	// E 한 키로 판자 조작 (누를 때만 처리)
	//  - 들고 있으면: 놓기
	//  - 손으로 잡고(지지) 있으면: 손 놓기 (고정점이 없으면 판자가 떨어짐)
	//  - 그 외: 조준한 판자 잡기
	// 기존 "E 길게 눌러 접합"은 제거됨. 고정은 본드건(폼)과 못으로 한다.
	// 고정된 판자를 조준하고 E를 길게 누르면 해체 (떼면 취소)
	if (!InValue.Get<bool>())
	{
		if (bDismantleHeld)
		{
			bDismantleHeld = false;
			MaterialInteractionComp->RequestCancelDismantle();
		}
		return;
	}

	if (MaterialInteractionComp->GetCarriedMaterial())
	{
		MaterialInteractionComp->RequestRelease();
		return;
	}

	// 팀원 배낭을 열어 둔 상태면 E로 닫는다
	ASOPlayerController* PC = Cast<ASOPlayerController>(Controller);
	const USOHUDWidget* HUD = PC ? PC->GetHUDWidget() : nullptr;
	if (HUD && HUD->IsViewingTeammateBackpack())
	{
		PC->TryToggleTeammateBackpack();
		return;
	}

	// 손으로 받치는 중이면 손 놓기 (고정점이 없으면 판자가 떨어짐)
	if (MaterialInteractionComp->IsSupporting())
	{
		MaterialInteractionComp->RequestReleaseSupport();
		return;
	}

	// 조준한 판자를 잡는다. 손이 하나라서 손에 든 것은 먼저 내려놓고 빈손이 된다
	if (MaterialInteractionComp->TryRequestGrab())
	{
		SelectHandSlot(ESOHandSlot::Empty);
		return;
	}

	// 고정된 판자를 조준했으면 해체 시작 (E를 누르고 있는 동안 진행)
	if (MaterialInteractionComp->TryRequestBeginDismantle())
	{
		bDismantleHeld = true;
		return;
	}

	// 앞에 배낭을 멘 팀원이 있으면 그 배낭을 연다 (드래그로 아이템 주고받기)
	if (PC && PC->TryToggleTeammateBackpack())
	{
		return;
	}

	// 잡을 판자도 팀원 배낭도 없으면 아이템 줍기·배낭 메기 (예전 F 키 동작)
	if (InventoryComp)
	{
		InventoryComp->RequestPickup();
		InventoryComp->RequestEquipBackpack();
	}
}

void ASOPlayerCharacter::HandleCarryRotateInput(const FInputActionValue& InValue)
{
	// 우클릭을 누르고 있는 동안만 true. 위아래 기울기는 HandleLookInput, 좌우 회전은 Q/E(HandleCarryYawInput)
	bCarryRotateHeld = InValue.Get<bool>();

	// 판자를 들고 있을 때만 Q/E 매핑을 켠다 (켜져 있는 동안 E는 상호작용 대신 회전)
	SyncCarryRotateMapping();

	// 우클릭을 누른 채로 판자를 새로 집거나 놓칠 수 있으므로, 누르고 있는 동안 0.1초마다 맞춰 준다
	FTimerManager& Timers = GetWorldTimerManager();
	if (bCarryRotateHeld)
	{
		Timers.SetTimer(CarryRotateSyncTimer, this, &ASOPlayerCharacter::SyncCarryRotateMapping, 0.1f, true);
	}
	else
	{
		Timers.ClearTimer(CarryRotateSyncTimer);
	}
}

void ASOPlayerCharacter::SyncCarryRotateMapping()
{
	SetCarryRotateMappingActive(bCarryRotateHeld && MaterialInteractionComp && MaterialInteractionComp->GetCarriedMaterial());
}

void ASOPlayerCharacter::HandleCarryYawInput(const FInputActionValue& InValue)
{
	const float Axis = InValue.Get<float>();
	const bool bCarrying = MaterialInteractionComp && MaterialInteractionComp->GetCarriedMaterial();
	if (!bCarryRotateHeld || !bCarrying)
	{
		// 판자를 놓쳤으면 E를 다시 상호작용으로 돌려준다
		SetCarryRotateMappingActive(false);
		return;
	}

	const UWorld* World = GetWorld();
	const float DeltaSeconds = World ? World->GetDeltaSeconds() : 0.f;
	MaterialInteractionComp->AddCarryYawInput(Axis * CarryYawSpeed * DeltaSeconds);
}

void ASOPlayerCharacter::SetCarryRotateMappingActive(bool bActive)
{
	if (bActive == bCarryRotateMappingActive || !CarryRotateMappingContext)
	{
		return;
	}

	const APlayerController* PC = Cast<APlayerController>(GetController());
	const ULocalPlayer* LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
	UEnhancedInputLocalPlayerSubsystem* Subsystem =
		LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	// 기본 매핑(우선순위 0)보다 높게 두어 E를 회전이 가져간다
	if (bActive)
	{
		Subsystem->AddMappingContext(CarryRotateMappingContext, 10);
	}
	else
	{
		Subsystem->RemoveMappingContext(CarryRotateMappingContext);
	}
	bCarryRotateMappingActive = bActive;
}

void ASOPlayerCharacter::HandleEquipSlotInput(int32 KeyIndex)
{
	if (KeyIndex < 0 || KeyIndex > static_cast<int32>(ESOHandSlot::Item1))
	{
		return;
	}

	const ESOHandSlot Requested = static_cast<ESOHandSlot>(KeyIndex);

	// 같은 키를 다시 누르면 빈손
	SelectHandSlot(Requested == HandSlot ? ESOHandSlot::Empty : Requested);
}

void ASOPlayerCharacter::HandleDropInput(const FInputActionValue& InValue)
{
	// G: 4·5번으로 든 아이템만 버린다. 빈손·본드건·네일건이면 아무것도 안 함
	const int32 InventoryIndex = HandSlotToInventoryIndex(HandSlot);
	if (InventoryIndex == INDEX_NONE || !InventoryComp)
	{
		return;
	}

	InventoryComp->Server_DropOwnSlot(InventoryIndex);
	SelectHandSlot(ESOHandSlot::Empty);
}

void ASOPlayerCharacter::HandleBackpackInput(const FInputActionValue& InValue)
{
	if (ASOPlayerController* PC = Cast<ASOPlayerController>(Controller))
	{
		PC->ToggleBackpackPanel();
	}
}

int32 ASOPlayerCharacter::HandSlotToInventoryIndex(ESOHandSlot InSlot)
{
	switch (InSlot)
	{
	case ESOHandSlot::Item0: return 0;
	case ESOHandSlot::Item1: return 1;
	default:                 return INDEX_NONE;
	}
}

void ASOPlayerCharacter::SelectHandSlot(ESOHandSlot NewSlot)
{
	if (!IsLocallyControlled())
	{
		return;
	}

	// 아이템 슬롯(4, 5)은 비어 있으면 고르지 않는다
	const int32 InventoryIndex = HandSlotToInventoryIndex(NewSlot);
	if (InventoryIndex != INDEX_NONE)
	{
		const FInventorySlot* Slot = InventoryComp ? InventoryComp->GetSlot(InventoryIndex) : nullptr;
		if (!Slot || Slot->IsEmpty())
		{
			return;
		}
	}

	// 도구(2, 3)를 꺼내면 들고 있던 판자는 놓는다 (손이 하나)
	const bool bTool = NewSlot == ESOHandSlot::BondGun || NewSlot == ESOHandSlot::NailGun;
	if (bTool && MaterialInteractionComp && MaterialInteractionComp->GetCarriedMaterial())
	{
		MaterialInteractionComp->RequestRelease();
	}

	// 빈손이 아니게 되면 손잡아주기를 푼다
	if (NewSlot != ESOHandSlot::Empty && ExtendHandComponent)
	{
		ExtendHandComponent->SetPullHeld(false);
	}

	// 본드건에서 다른 걸로 바꾸면 분사 중지
	if (bBondSprayHeld && NewSlot != ESOHandSlot::BondGun)
	{
		bBondSprayHeld = false;
		if (BondGunComp)
		{
			BondGunComp->RequestSpray(false);
		}
	}
	bItemUseHeld = false;
	bNailFireHeld = false;

	// 본드건·네일건 모델과 장착 상태는 서버가 복제한다
	if (BondGunComp)
	{
		const bool bWantBondGun = NewSlot == ESOHandSlot::BondGun;
		if (bWantBondGun != BondGunComp->IsEquipped())
		{
			BondGunComp->RequestSetEquipped(bWantBondGun);
		}
	}
	if (NailGunComp)
	{
		const bool bWantNailGun = NewSlot == ESOHandSlot::NailGun;
		if (bWantNailGun != NailGunComp->IsEquipped())
		{
			NailGunComp->RequestSetEquipped(bWantNailGun);
		}
	}

	HandSlot = NewSlot;
	bHasSomething = HandSlot != ESOHandSlot::Empty;
	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetHasSomething(bHasSomething);
	}
	if (!HasAuthority())
	{        
		Server_SetAnimHasSomething(NewSlot);
	}
}

void ASOPlayerCharacter::UseHeldItem()
{
	const int32 InventoryIndex = HandSlotToInventoryIndex(HandSlot);
	const FInventorySlot* Slot = (InventoryComp && InventoryIndex != INDEX_NONE) ? InventoryComp->GetSlot(InventoryIndex) : nullptr;
	if (!Slot || Slot->IsEmpty())
	{
		// 다 쓰거나 옮겨서 슬롯이 비었으면 빈손으로
		SelectHandSlot(ESOHandSlot::Empty);
		return;
	}

	const FSOItemData* ItemData = InventoryComp->FindItemData(Slot->ItemID);
	if (!ItemData)
	{
		return;
	}

	// 본드 아이템: 본드건 탄창 충전 / 못 아이템: 네일건 탄창 충전 (탄창이 찰 때까지만. 판단은 서버)
	if (ItemData->bIsJointItem && ItemData->bConsumeRemaining && BondGunComp)
	{
		BondGunComp->RequestRefillFromSlot(InventoryIndex);
	}
	else if (USONailGunComponent::IsNailItem(ItemData) && NailGunComp)
	{
		NailGunComp->RequestRefillFromSlot(InventoryIndex);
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

void ASOPlayerCharacter::OnRep_Something()
{
	if (bHasSomething)
	{
		if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(GetMesh()->GetAnimInstance()))
		{
			AnimInst->SetHasSomething(bHasSomething);
		}
	}
	else
	{
		if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(GetMesh()->GetAnimInstance()))
		{
			AnimInst->SetHasSomething(bHasSomething);
		}
	}
}

void ASOPlayerCharacter::Server_SetAnimHasSomething_Implementation(ESOHandSlot NewSlot)
{
	HandSlot = NewSlot;
	bHasSomething = HandSlot != ESOHandSlot::Empty;
	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetHasSomething(bHasSomething);
	}
}

void ASOPlayerCharacter::Server_GetAnimSpeed_Implementation(float Temp)
{
	CurrentAnimSpeed = Temp;
	if (USOAnimInstance* AnimInst = Cast<USOAnimInstance>(GetMesh()->GetAnimInstance()))
	{
		AnimInst->SetSpeed(CurrentAnimSpeed);
	}
}

void ASOPlayerCharacter::Server_SetSprint_Implementation(bool Temp)
{
	ApplySprint(Temp);
}
