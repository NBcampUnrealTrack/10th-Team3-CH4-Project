// SOPlayerController.cpp

#include "Player/Controller/SOPlayerController.h"

#include "Blueprint/UserWidget.h"
#include "Components/InputComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameMode/SOGameMode.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "InputCoreTypes.h"
#include "SOInventory/SOBackpack.h"
#include "SOInventory/SOInventoryComponent.h"
#include "InputMappingContext.h"
#include "UI/SOHUDWidget.h"
#include "UI/SOPauseMenuWidget.h"
#include "Cinematics/SOCinematicSubsystem.h"

void ASOPlayerController::ClientPlayIntro_Implementation()
{
	if (USOCinematicSubsystem* Cinematics = GetWorld() ? GetWorld()->GetSubsystem<USOCinematicSubsystem>() : nullptr)
	{
		Cinematics->PlayIntroLocal();
	}
}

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

#if !UE_BUILD_SHIPPING
	if (InputComponent)
	{
		InputComponent->BindKey(EKeys::Z, IE_Pressed, this, &ThisClass::HandleDebugReviveInput);
	}
#endif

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

	// 메뉴에서 맵을 이동해도 뷰포트의 UIOnly 입력 모드는 남을 수 있다.
	ApplyGameInputMode();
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

void ASOPlayerController::HandleDebugReviveInput()
{
#if !UE_BUILD_SHIPPING
	const ASOGameState* State = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	const ASOMatchPlayerState* MatchPlayer = GetPlayerState<ASOMatchPlayerState>();
	if (IsLocalController() && !IsPauseMenuOpen() && !IsBackpackPanelOpen() && !IsMoveInputIgnored()
		&& IsValid(GetPawn()) && State && State->GetMatchPhase() == ESOMatchPhase::InProgress
		&& MatchPlayer && !MatchPlayer->IsDead())
	{
		ServerDebugReviveTeammates(State->GetMatchId());
	}
#endif
}

void ASOPlayerController::ServerDebugReviveTeammates_Implementation(int32 MatchId)
{
#if !UE_BUILD_SHIPPING
	if (ASOGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASOGameMode>() : nullptr)
	{
		Mode->DebugReviveTeammates(this, MatchId);
	}
#endif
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

	// 배낭 패널이 열려 있었으면 커서를 계속 보이게 둔다
	ApplyGameInputMode();

	if (APawn* ControlledPawn = GetPawn())
	{
		ControlledPawn->EnableInput(this);
	}
}

bool ASOPlayerController::IsBackpackPanelOpen() const
{
	return HUDWidget && HUDWidget->IsBackpackOpen();
}

void ASOPlayerController::ToggleBackpackPanel()
{
	// Tab: 내 배낭 패널 열기/닫기. 배낭을 메고 있지 않으면 열리지 않는다 (HUD가 판단)
	if (!IsLocalController() || !HUDWidget || IsPauseMenuOpen())
	{
		return;
	}

	HUDWidget->SetBackpackOpen(!HUDWidget->IsBackpackOpen());
	ApplyGameInputMode();
}

bool ASOPlayerController::TryToggleTeammateBackpack()
{
	if (!IsLocalController() || !HUDWidget || IsPauseMenuOpen())
	{
		return false;
	}

	// 이미 팀원 배낭을 보고 있으면 E로 닫는다
	if (HUDWidget->IsViewingTeammateBackpack())
	{
		HUDWidget->CloseTeammateBackpack();
		return true;
	}

	APawn* MyPawn = GetPawn();
	const USOInventoryComponent* MyInventory = MyPawn ? MyPawn->FindComponentByClass<USOInventoryComponent>() : nullptr;
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!MyInventory || !GameState)
	{
		return false;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector ViewDir = ViewRotation.Vector();

	const float MaxDistance = MyInventory->GetMaxBackpackAccessDistance();
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(TeammateBackpackAimAngle));

	// 접근 거리 안에서 배낭을 멘 팀원 중 화면 중앙에 가장 가까운 사람
	APawn* BestTeammate = nullptr;
	float BestDot = MinDot;
	for (const APlayerState* PS : GameState->PlayerArray)
	{
		APawn* Other = PS ? PS->GetPawn() : nullptr;
		if (!Other || Other == MyPawn)
		{
			continue;
		}

		const USOInventoryComponent* OtherInventory = Other->FindComponentByClass<USOInventoryComponent>();
		const ASOBackpack* Backpack = OtherInventory ? OtherInventory->GetEquippedBackpack() : nullptr;
		if (!IsValid(Backpack))
		{
			continue;
		}

		// 거리는 서버(CanAccessInventory)와 같은 기준: 내 위치 ↔ 배낭 위치
		if (FVector::Dist(MyPawn->GetActorLocation(), Backpack->GetActorLocation()) > MaxDistance)
		{
			continue;
		}

		const float Dot = FVector::DotProduct(ViewDir, (Other->GetActorLocation() - ViewLocation).GetSafeNormal());
		if (Dot >= BestDot)
		{
			BestDot = Dot;
			BestTeammate = Other;
		}
	}

	if (!BestTeammate)
	{
		return false;
	}

	HUDWidget->OpenTeammateBackpack(BestTeammate);
	ApplyGameInputMode();
	return HUDWidget->IsViewingTeammateBackpack();
}

void ASOPlayerController::ApplyGameInputMode()
{
	// 일시정지 메뉴가 떠 있으면 메뉴가 입력 모드를 관리한다 (닫힐 때 다시 호출됨)
	if (!IsLocalController() || IsPauseMenuOpen())
	{
		return;
	}

	if (IsBackpackPanelOpen())
	{
		// 배낭이 열려 있는 동안: 커서로 슬롯을 끌어 옮길 수 있게 UI 입력도 받는다. 이동 키는 그대로 동작
		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
		SetShowMouseCursor(true);
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
	}
}
