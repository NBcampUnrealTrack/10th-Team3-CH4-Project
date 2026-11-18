// SOMainMenuGameMode.cpp

#include "UI/SOMainMenuGameMode.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "EngineUtils.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "Tests/Network/NetworkTestSessionSubsystem.h"
#include "UI/SOMainMenuWidget.h"

ASOMainMenuPlayerController::ASOMainMenuPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
	bShowMouseCursor = true;
	bAutoManageActiveCameraTarget = false; // 메뉴 카메라를 직접 정한다
	MenuWidgetClass = USOMainMenuWidget::StaticClass();
}

void ASOMainMenuPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController())
	{
		return;
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UNetworkTestSessionSubsystem* Sessions = GameInstance->GetSubsystem<UNetworkTestSessionSubsystem>())
		{
			Sessions->BindWindowClose();
		}
	}

	// 배경을 도는 카메라
	Center = OrbitCenter;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("MenuOrbit")))
		{
			Center = It->GetActorLocation();
			break;
		}
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	MenuCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, Params);
	if (MenuCamera)
	{
		if (UCameraComponent* Camera = MenuCamera->GetCameraComponent())
		{
			Camera->SetFieldOfView(CameraFOV);
			Camera->bConstrainAspectRatio = false;
		}
		UpdateCamera();
		SetViewTarget(MenuCamera);
	}

	Menu = CreateWidget<USOMainMenuWidget>(this, MenuWidgetClass ? MenuWidgetClass.Get() : USOMainMenuWidget::StaticClass());
	if (Menu)
	{
		Menu->AddToViewport();
		FInputModeUIOnly Input;
		Input.SetWidgetToFocus(Menu->TakeWidget());
		Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Input);
	}
}

void ASOMainMenuPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (MenuCamera)
	{
		OrbitAngle = FMath::Fmod(OrbitAngle + OrbitDegreesPerSecond * DeltaSeconds, 360.f);
		UpdateCamera();
	}
}

void ASOMainMenuPlayerController::UpdateCamera()
{
	const float Radians = FMath::DegreesToRadians(OrbitAngle);
	const FVector Location = Center + FVector(FMath::Cos(Radians) * OrbitRadius, FMath::Sin(Radians) * OrbitRadius, OrbitHeight);
	FRotator Look = (Center - Location).Rotation();
	Look.Yaw += LookYawOffset;
	MenuCamera->SetActorLocationAndRotation(Location, Look);
}

ASOMainMenuGameMode::ASOMainMenuGameMode()
{
	PlayerControllerClass = ASOMainMenuPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
	HUDClass = AHUD::StaticClass();
}
