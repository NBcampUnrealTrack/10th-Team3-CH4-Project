// SOPlayerController.cpp

#include "Player/Controller/SOPlayerController.h"

#include "Blueprint/UserWidget.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Pawn.h"
#include "InputMappingContext.h"
#include "UI/SOHUDWidget.h"
#include "UI/SOPauseMenuWidget.h"

void ASOPlayerController::BeginPlay()
{
	Super::BeginPlay();
	EnsureLocalUI();
}

void ASOPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	// 클라이언트는 BeginPlay 시점에 아직 LocalPlayer가 없을 수 있음
	EnsureLocalUI();
}

void ASOPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PauseMenu)
	{
		PauseMenu->RemoveFromParent();
		PauseMenu = nullptr;
	}

	if (HUDWidget)
	{
		HUDWidget->BindPawn(nullptr);
		HUDWidget->RemoveFromParent();
		HUDWidget = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

void ASOPlayerController::SetPawn(APawn* InPawn)
{
	Super::SetPawn(InPawn);

	if (!IsLocalController())
	{
		return;
	}

	if (HUDWidget)
	{
		HUDWidget->BindPawn(InPawn);
	}

	// 메뉴가 열린 채로 리스폰되면 새 폰 입력도 막아 둠
	if (InPawn && IsPauseMenuOpen())
	{
		InPawn->DisableInput(this);
	}
}

void ASOPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent))
	{
		if (PauseAction)
		{
			EIC->BindAction(PauseAction, ETriggerEvent::Started, this, &ASOPlayerController::HandlePauseInput);
		}
	}
}

void ASOPlayerController::EnsureLocalUI()
{
	if (!IsLocalController() || !GetLocalPlayer())
	{
		return;
	}

	AddUIMappingContext();

	if (!HUDWidget && HUDWidgetClass)
	{
		HUDWidget = CreateWidget<USOHUDWidget>(this, HUDWidgetClass);
		if (HUDWidget)
		{
			HUDWidget->AddToViewport(HUDZOrder);
			HUDWidget->BindPawn(GetPawn());
		}
	}
}

void ASOPlayerController::AddUIMappingContext()
{
	if (!UIMappingContext)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		if (!Subsystem->HasMappingContext(UIMappingContext))
		{
			Subsystem->AddMappingContext(UIMappingContext, UIMappingPriority);
		}
	}
}

void ASOPlayerController::HandlePauseInput()
{
	TogglePauseMenu();
}

bool ASOPlayerController::IsPauseMenuOpen() const
{
	return PauseMenu && PauseMenu->IsInViewport();
}

void ASOPlayerController::TogglePauseMenu()
{
	if (IsPauseMenuOpen())
	{
		ClosePauseMenu();
	}
	else
	{
		OpenPauseMenu();
	}
}

void ASOPlayerController::OpenPauseMenu()
{
	if (!IsLocalController() || !PauseMenuClass || IsPauseMenuOpen())
	{
		return;
	}

	if (!PauseMenu)
	{
		PauseMenu = CreateWidget<USOPauseMenuWidget>(this, PauseMenuClass);
		if (!PauseMenu)
		{
			return;
		}
	}

	PauseMenu->AddToViewport(PauseMenuZOrder);

	// 멀티플레이라 게임 시간은 멈추지 않음. 이 플레이어 입력만 막음
	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(PauseMenu->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);
	SetShowMouseCursor(true);

	if (APawn* ControlledPawn = GetPawn())
	{
		ControlledPawn->DisableInput(this);
		ControlledPawn->ConsumeMovementInputVector();
	}

	PauseMenu->NotifyOpened();
}

void ASOPlayerController::ClosePauseMenu()
{
	if (!IsPauseMenuOpen())
	{
		return;
	}

	PauseMenu->RemoveFromParent();

	SetInputMode(FInputModeGameOnly());
	SetShowMouseCursor(false);

	if (APawn* ControlledPawn = GetPawn())
	{
		ControlledPawn->EnableInput(this);
	}
}
