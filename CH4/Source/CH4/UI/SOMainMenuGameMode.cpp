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
	PrimaryActorTick.bCanEverTick = false;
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

	// 고정 카메라. 레벨에 "MenuCamera" 태그 카메라가 있으면 그 시점을 그대로 쓴다
	for (TActorIterator<ACameraActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("MenuCamera")))
		{
			MenuCamera = *It;
			break;
		}
	}
	if (!MenuCamera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FRotator Look = (CameraLookAt - CameraLocation).Rotation();
		MenuCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform(Look, CameraLocation), Params);
		if (MenuCamera)
		{
			if (UCameraComponent* Camera = MenuCamera->GetCameraComponent())
			{
				Camera->SetFieldOfView(CameraFOV);
			}
		}
	}
	if (MenuCamera)
	{
		if (UCameraComponent* Camera = MenuCamera->GetCameraComponent())
		{
			Camera->bConstrainAspectRatio = false; // 어떤 화면비에서도 검은 띠 없이
		}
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

ASOMainMenuGameMode::ASOMainMenuGameMode()
{
	PlayerControllerClass = ASOMainMenuPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
	HUDClass = AHUD::StaticClass();
}
