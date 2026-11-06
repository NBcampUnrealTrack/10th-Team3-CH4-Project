#include "NetworkTestCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "NetworkTestGameMode.h"
#include "NetworkTestGameState.h"
#include "UObject/ConstructorHelpers.h"

ANetworkTestCharacter::ANetworkTestCharacter()
{
	bReplicates = true;
	bAlwaysRelevant = true; // Tiny connection fixture: both pawns must be observable.
	GetCharacterMovement()->MaxWalkSpeed = 350.0f;
	GetCharacterMovement()->DefaultLandMovementMode = MOVE_None;

	UStaticMeshComponent* Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("NetworkTestBody"));
	Body->SetupAttachment(GetRootComponent());
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeScale3D(FVector(0.5f, 0.5f, 1.5f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded())
	{
		Body->SetStaticMesh(Cube.Object);
	}

	USpringArmComponent* Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("NetworkTestCameraArm"));
	Arm->SetupAttachment(GetRootComponent());
	Arm->TargetArmLength = 450.0f;
	Arm->SetRelativeRotation(FRotator(-30.0f, 0.0f, 0.0f));
	Arm->SetRelativeLocation(FVector(0.0f, 0.0f, 60.0f));
	UCameraComponent* Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("NetworkTestCamera"));
	Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
}

void ANetworkTestCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	PlayerInputComponent->BindAxisKey(EKeys::MouseX, this, &ANetworkTestCharacter::Turn);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ANetworkTestCharacter::BeginTestJump);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACharacter::StopJumping);
}

void ANetworkTestCharacter::Tick(float DeltaSeconds)
{
	RefreshMovementGate();
	Super::Tick(DeltaSeconds);
	if (IsLocallyControlled() && bMovementUnlocked)
	{
		if (const APlayerController* PC = Cast<APlayerController>(GetController()))
		{
			// Fixture-only raw keyboard input avoids adding project input assets or settings.
			Forward(float(PC->IsInputKeyDown(EKeys::W)) - float(PC->IsInputKeyDown(EKeys::S)));
			Right(float(PC->IsInputKeyDown(EKeys::D)) - float(PC->IsInputKeyDown(EKeys::A)));
		}
	}
}

void ANetworkTestCharacter::BeginPlay()
{
	Super::BeginPlay();
	GetCharacterMovement()->DisableMovement();
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST MovementGate Authority=%d Enabled=0"), HasAuthority() ? 1 : 0);
	RefreshMovementGate();
}

void ANetworkTestCharacter::RefreshMovementGate()
{
	const ANetworkTestGameState* State = GetWorld()->GetGameState<ANetworkTestGameState>();
	const bool bCanMove = State && State->GetReadiness().bStarted;
	if (bCanMove != bMovementUnlocked)
	{
		bMovementUnlocked = bCanMove;
		if (bCanMove)
		{
			GetCharacterMovement()->DefaultLandMovementMode = MOVE_Walking;
			GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		}
		else
		{
			GetCharacterMovement()->DisableMovement();
			StopJumping();
		}
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST MovementGate Authority=%d Enabled=%d"),
			HasAuthority() ? 1 : 0, bCanMove ? 1 : 0);
	}
}

void ANetworkTestCharacter::BeginTestJump()
{
	if (bMovementUnlocked)
	{
		Jump();
	}
}

void ANetworkTestCharacter::Forward(float Value)
{
	AddMovementInput(GetActorForwardVector(), Value);
}

void ANetworkTestCharacter::Right(float Value)
{
	AddMovementInput(GetActorRightVector(), Value);
}

void ANetworkTestCharacter::Turn(float Value)
{
	if (bMovementUnlocked)
	{
		AddControllerYawInput(Value);
	}
}
