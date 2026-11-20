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
#include "UI/SOMatchGuideWidget.h"
#include "UI/SOPauseMenuWidget.h"
#include "Cinematics/SOCinematicSubsystem.h"
#include "GameMode/SOGameMode.h"
#include "GameMode/SOGameState.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "UI/SOResultWidget.h"
#include "UI/SOSpectateWidget.h"
#include "Player/Controller/SOSpectateCamera.h"
#include "GameMode/SOMatchPlayerState.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/SpringArmComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// 결과 화면 확인용 서버 치트
	FAutoConsoleCommandWithWorld CmdMatchFail(
		TEXT("so.Match.Fail"),
		TEXT("Server cheat. Kill every player so the match fails (shows the fail result screen)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			ASOGameMode* GameMode = World ? World->GetAuthGameMode<ASOGameMode>() : nullptr;
			const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
			if (!GameMode || !GameState)
			{
				return;
			}
			const TArray<APlayerState*> Players = GameState->PlayerArray;
			for (APlayerState* PlayerState : Players)
			{
				GameMode->KillPlayer(PlayerState, GameMode->GetMatchId());
			}
		}),
		ECVF_Cheat);

	FAutoConsoleCommandWithWorld CmdMatchClear(
		TEXT("so.Match.Clear"),
		TEXT("Server cheat. Clear the match as the first player (escape cinematic, then the clear result screen)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			ASOGameMode* GameMode = World ? World->GetAuthGameMode<ASOGameMode>() : nullptr;
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (GameMode && PC && PC->GetPawn())
			{
				GameMode->TryClearMatch(PC->GetPawn(), GameMode->GetMatchId());
			}
		}),
		ECVF_Cheat);

	// 관전 확인용: 서버(호스트) 플레이어만 죽인다. 다른 사람이 살아 있으면 관전이 시작된다
	FAutoConsoleCommandWithWorld CmdMatchKillHost(
		TEXT("so.Match.KillHost"),
		TEXT("Server cheat. Kill only the host player (others keep playing, the host starts spectating)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			ASOGameMode* GameMode = World ? World->GetAuthGameMode<ASOGameMode>() : nullptr;
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (GameMode && PC && PC->PlayerState)
			{
				GameMode->KillPlayer(PC->PlayerState, GameMode->GetMatchId());
			}
		}),
		ECVF_Cheat);
}

ASOPlayerController::ASOPlayerController()
{
	ResultScreenClass = USOResultWidget::StaticClass();
	SpectateWidgetClass = USOSpectateWidget::StaticClass();
	MatchGuideWidgetClass = USOMatchGuideWidget::StaticClass();

	// 캐릭터와 같은 시점·행동 액션 (BP 에서 바꿀 수 있다)
	static ConstructorHelpers::FObjectFinder<UInputAction> LookFinder(TEXT("/Game/Stick_On/Input/InputAction/IA_Look.IA_Look"));
	static ConstructorHelpers::FObjectFinder<UInputAction> NextFinder(TEXT("/Game/Stick_On/Input/InputAction/IA_Action.IA_Action"));
	SpectateLookAction = LookFinder.Object;
	SpectateNextAction = NextFinder.Object;
}

// ── 관전 ────────────────────────────────────────────────────────────────

void ASOPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime); // 입력 처리가 먼저 끝나야 이번 프레임 마우스 값을 읽을 수 있다
	UpdateSpectate(DeltaTime);
}

void ASOPlayerController::UpdateSpectate(float DeltaTime)
{
	if (!IsLocalController())
	{
		return;
	}

	const ASOGameState* State = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	const ASOMatchPlayerState* Me = GetPlayerState<ASOMatchPlayerState>();
	const bool bInProgress = State && State->GetMatchPhase() == ESOMatchPhase::InProgress;
	if (!bInProgress || !Me || !Me->IsDead())
	{
		if (bSpectating)
		{
			// 경기 중에 되살아났으면 조작을 돌려준다. 경기가 끝났으면 결과 화면·시네마틱이 입력을 맡는다
			StopSpectate(bInProgress);
		}
		return;
	}

	if (!bSpectating)
	{
		StartSpectate();
	}

	// 일시정지 메뉴를 닫으면 폰 입력이 다시 켜지므로, 죽은 몸이 도구를 쓰거나 돌지 않게 계속 막는다
	APawn* OwnPawn = GetPawn();
	if (OwnPawn && OwnPawn->InputEnabled() && !IsPauseMenuOpen())
	{
		OwnPawn->DisableInput(this);
	}

	// 보던 사람이 죽거나 나가면 다음 사람으로
	const ASOMatchPlayerState* TargetState = SpectateTarget.IsValid() ? SpectateTarget->GetPlayerState<ASOMatchPlayerState>() : nullptr;
	if (!TargetState || TargetState->IsDead())
	{
		PickSpectateTarget(0);
	}

	// 마우스: 캐릭터 시점과 같은 감도로 궤도를 돈다
	const UEnhancedPlayerInput* Input = Cast<UEnhancedPlayerInput>(PlayerInput);
	if (Input && !IsPauseMenuOpen())
	{
		if (SpectateLookAction)
		{
			const FVector2D Look = Input->GetActionValue(SpectateLookAction).Get<FVector2D>();
			const bool bLegacyScale = GetDefault<UInputSettings>()->bEnableLegacyInputScales;
			SpectateRotation.Yaw = FRotator::NormalizeAxis(SpectateRotation.Yaw + Look.X * (bLegacyScale ? 2.5f : 1.f));
			SpectateRotation.Pitch = FMath::Clamp(SpectateRotation.Pitch + Look.Y * (bLegacyScale ? -2.5f : 1.f), SpectateMinPitch, SpectateMaxPitch);
		}

		const bool bNext = SpectateNextAction && Input->GetActionValue(SpectateNextAction).Get<bool>();
		if (bNext && !bSpectateNextHeld)
		{
			PickSpectateTarget(1);
		}
		bSpectateNextHeld = bNext;
	}

	if (SpectateCamera && SpectateTarget.IsValid())
	{
		const APawn* Target = SpectateTarget.Get();
		const FVector Feet = Target->GetActorLocation() - FVector(0.f, 0.f, Target->GetDefaultHalfHeight());
		SpectateCamera->SetActorLocationAndRotation(Feet + FVector(0.f, 0.f, SpectatePivotHeight), SpectateRotation);
	}
}

void ASOPlayerController::StartSpectate()
{
	if (!SpectateCamera)
	{
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpectateCamera = GetWorld()->SpawnActor<ASOSpectateCamera>(ASOSpectateCamera::StaticClass(), FTransform::Identity, Params);
	}
	if (!SpectateCamera)
	{
		return;
	}

	bSpectating = true;
	bSpectateNextHeld = true; // 죽는 순간 누르고 있던 클릭으로 바로 넘어가지 않게
	SpectateCamera->GetArm()->TargetArmLength = SpectateArmLength;
	SpectateRotation = FRotator(-15.f, GetControlRotation().Yaw, 0.f);

	SpectateTarget = nullptr;
	PickSpectateTarget(0);
	if (const APawn* Target = SpectateTarget.Get())
	{
		const FVector Feet = Target->GetActorLocation() - FVector(0.f, 0.f, Target->GetDefaultHalfHeight());
		SpectateCamera->SetActorLocationAndRotation(Feet + FVector(0.f, 0.f, SpectatePivotHeight), SpectateRotation);
	}
	SetViewTargetWithBlend(SpectateCamera, 0.6f, VTBlend_Cubic);

	if (APawn* OwnPawn = GetPawn())
	{
		OwnPawn->DisableInput(this);
	}
	if (IsBackpackPanelOpen())
	{
		ToggleBackpackPanel();
	}

	if (HUDWidget)
	{
		SavedHUDVisibility = HUDWidget->GetVisibility();
		HUDWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (!SpectateWidget && SpectateWidgetClass)
	{
		SpectateWidget = CreateWidget<USOSpectateWidget>(this, SpectateWidgetClass);
	}
	if (SpectateWidget && !SpectateWidget->IsInViewport())
	{
		SpectateWidget->AddToViewport(ResultScreenZOrder - 10);
	}
	PickSpectateTarget(0); // 이름 표시를 맞춘다
}

void ASOPlayerController::StopSpectate(bool bRestorePawnInput)
{
	bSpectating = false;
	SpectateTarget = nullptr;

	// 시네마틱이 이미 카메라를 가져갔으면 건드리지 않는다
	if (SpectateCamera && GetViewTarget() == SpectateCamera)
	{
		SetViewTarget(GetPawn());
	}
	if (SpectateCamera)
	{
		SpectateCamera->Destroy();
		SpectateCamera = nullptr;
	}

	if (SpectateWidget)
	{
		SpectateWidget->RemoveFromParent();
	}
	if (HUDWidget)
	{
		HUDWidget->SetVisibility(SavedHUDVisibility);
	}

	APawn* OwnPawn = GetPawn();
	if (bRestorePawnInput && OwnPawn && !IsPauseMenuOpen())
	{
		OwnPawn->EnableInput(this);
	}
}

void ASOPlayerController::GetSpectateCandidates(TArray<APawn*>& Out) const
{
	Out.Reset();
	const AGameStateBase* State = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!State)
	{
		return;
	}
	for (APlayerState* Member : State->PlayerArray)
	{
		const ASOMatchPlayerState* MatchPlayer = Cast<ASOMatchPlayerState>(Member);
		APawn* MemberPawn = Member ? Member->GetPawn() : nullptr;
		if (MatchPlayer && !MatchPlayer->IsDead() && !MatchPlayer->IsOnlyASpectator() && MemberPawn && MemberPawn != GetPawn())
		{
			Out.Add(MemberPawn);
		}
	}
}

void ASOPlayerController::PickSpectateTarget(int32 Step)
{
	TArray<APawn*> Candidates;
	GetSpectateCandidates(Candidates);
	if (Candidates.Num() == 0)
	{
		SpectateTarget = nullptr; // 볼 사람이 없으면 카메라는 그 자리에 둔다 (곧 경기가 끝난다)
		return;
	}

	const int32 Current = Candidates.IndexOfByKey(SpectateTarget.Get());
	const int32 Index = Current == INDEX_NONE ? 0 : (Current + Step) % Candidates.Num();
	SpectateTarget = Candidates[Index];

	if (SpectateWidget)
	{
		const APlayerState* TargetState = Candidates[Index]->GetPlayerState();
		SpectateWidget->SetTargetName(TargetState ? FText::FromString(TargetState->GetPlayerName()) : NSLOCTEXT("SOSpectate", "Teammate", "팀원"));
	}
}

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
	GetWorldTimerManager().ClearTimer(ResultCheckTimer);
	if (bSpectating)
	{
		StopSpectate(false);
	}
	if (SpectateWidget)
	{
		SpectateWidget->RemoveFromParent();
		SpectateWidget = nullptr;
	}
	if (MatchGuideWidget)
	{
		MatchGuideWidget->RemoveFromParent();
		MatchGuideWidget = nullptr;
	}
	if (ResultScreen)
	{
		ResultScreen->RemoveFromParent();
		ResultScreen = nullptr;
	}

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
	// HUD 를 따라 숨고 보이는 안내. HUD 보다 한 칸 위
	if (!MatchGuideWidget && MatchGuideWidgetClass)
	{
		MatchGuideWidget = CreateWidget<USOMatchGuideWidget>(this, MatchGuideWidgetClass);
		if (MatchGuideWidget)
		{
			MatchGuideWidget->AddToViewport(HUDZOrder + 1);
		}
	}

	// 경기 단계는 GameState 복제가 늦게 올 수 있어 이벤트 대신 짧은 주기로 본다
	if (!GetWorldTimerManager().IsTimerActive(ResultCheckTimer))
	{
		GetWorldTimerManager().SetTimer(ResultCheckTimer, this, &ASOPlayerController::UpdateResultScreen, 0.2f, true);
	}

	// 메뉴에서 맵을 이동해도 뷰포트의 UIOnly 입력 모드는 남을 수 있다.
	ApplyGameInputMode();
}

bool ASOPlayerController::IsResultScreenOpen() const
{
	return ResultScreen && ResultScreen->IsInViewport();
}

void ASOPlayerController::UpdateResultScreen()
{
	const ASOGameState* State = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	const ESOMatchPhase Phase = State ? State->GetMatchPhase() : ESOMatchPhase::None;
	const bool bCleared = Phase == ESOMatchPhase::ClearResult;
	const bool bShow = bCleared || Phase == ESOMatchPhase::FailResult;

	if (State)
	{
		RecordHeights(State);
	}

	if (!bShow)
	{
		if (IsResultScreenOpen())
		{
			// 재도전으로 새 경기가 시작되면 닫고 게임 입력으로 돌린다
			ResultScreen->RemoveFromParent();
			ApplyGameInputMode();
			if (APawn* ControlledPawn = GetPawn())
			{
				ControlledPawn->EnableInput(this);
			}
		}
		return;
	}

	if (!ResultScreen && ResultScreenClass)
	{
		ResultScreen = CreateWidget<USOResultWidget>(this, ResultScreenClass);
	}
	if (!ResultScreen)
	{
		return;
	}

	// 플레이 시간: 클리어는 클리어 시각, 실패는 경기가 끝난 시각까지
	const float Seconds = bCleared && State->GetClearTime() >= 0.f ? State->GetClearTime() : State->GetMatchTime();

	// 플레이어별 높이 기록 → 결과 화면 줄 (선 색은 입장 순서대로)
	static const FLinearColor LineColors[] = {
		FLinearColor(FColor(0xE0, 0x78, 0x2F)), // 주황
		FLinearColor(FColor(0x3E, 0x7C, 0xB1)), // 파랑
		FLinearColor(FColor(0x4C, 0x9A, 0x55)), // 초록
		FLinearColor(FColor(0x8A, 0x5B, 0xB0)), // 보라
	};
	TArray<FSOResultLine> Lines;
	for (const TPair<TWeakObjectPtr<APlayerState>, FHeightTrack>& Track : HeightTracks)
	{
		const APlayerState* Member = Track.Key.Get();
		if (!Member)
		{
			continue;
		}
		FSOResultLine& Line = Lines.AddDefaulted_GetRef();
		FString Name = Member->GetPlayerName().Left(12);
		if (Member == PlayerState)
		{
			Name += TEXT(" (나)");
		}
		Line.Name = FText::FromString(Name);
		Line.Color = LineColors[(Lines.Num() - 1) % UE_ARRAY_COUNT(LineColors)];
		Line.MaxRise = Track.Value.MaxRise;
		Line.Points = Track.Value.Points;
		// 마지막 기록이 끝 시각보다 이르면 끝까지 이어 그린다
		if (Line.Points.Num() > 0 && Line.Points.Last().X < Seconds)
		{
			Line.Points.Add(FVector2f(Seconds, Line.Points.Last().Y));
		}
	}
	ResultScreen->ShowResult(bCleared, Seconds, Lines);

	if (IsResultScreenOpen())
	{
		return;
	}

	ResultScreen->AddToViewport(ResultScreenZOrder);
	ResultScreen->NotifyOpened();
	if (APawn* ControlledPawn = GetPawn())
	{
		ControlledPawn->DisableInput(this);
		ControlledPawn->ConsumeMovementInputVector();
	}
	ApplyGameInputMode();
}

void ASOPlayerController::RecordHeights(const ASOGameState* State)
{
	// 새 경기(재도전 포함)가 준비되면 기록을 비운다
	if (State->GetMatchId() != TrackedMatchId || State->GetMatchPhase() == ESOMatchPhase::WaitingToStart)
	{
		TrackedMatchId = State->GetMatchId();
		HeightTracks.Reset();
		NextHeightSampleTime = 0.f;
	}
	if (State->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		return;
	}

	const float MatchTime = State->GetMatchTime();
	if (MatchTime < NextHeightSampleTime)
	{
		return;
	}
	NextHeightSampleTime = MatchTime + 1.f;

	for (APlayerState* Member : State->PlayerArray)
	{
		const APawn* MemberPawn = Member ? Member->GetPawn() : nullptr;
		if (!MemberPawn || Member->IsOnlyASpectator())
		{
			continue;
		}

		TPair<TWeakObjectPtr<APlayerState>, FHeightTrack>* Found = HeightTracks.FindByPredicate(
			[Member](const TPair<TWeakObjectPtr<APlayerState>, FHeightTrack>& Entry) { return Entry.Key.Get() == Member; });
		const float Z = MemberPawn->GetActorLocation().Z;
		if (!Found)
		{
			Found = &HeightTracks.Emplace_GetRef(Member, FHeightTrack());
			Found->Value.StartZ = Z;
		}

		const float Rise = Z - Found->Value.StartZ;
		Found->Value.MaxRise = FMath::Max(Found->Value.MaxRise, Rise);
		Found->Value.Points.Add(FVector2f(MatchTime, Rise));
	}
}

void ASOPlayerController::RequestRetry()
{
	const ASOGameState* State = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	if (!State || State->GetMatchPhase() != ESOMatchPhase::FailResult)
	{
		return;
	}
	if (ResultScreen)
	{
		ResultScreen->SetRetryPending();
	}
	ServerRequestRetry(State->GetMatchId());
}

void ASOPlayerController::ServerRequestRetry_Implementation(int32 MatchId)
{
	// 단계·경기 번호 확인은 RetryMatch 가 한다. 두 사람이 동시에 눌러도 한 번만 받아들여진다
	if (ASOGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ASOGameMode>() : nullptr)
	{
		GameMode->RetryMatch(MatchId);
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

	if (IsResultScreenOpen())
	{
		// 결과 화면: 버튼을 누를 수 있게 커서를 보이고 화면에 포커스
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(ResultScreen->TakeWidget());
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
		SetShowMouseCursor(true);
	}
	else if (IsBackpackPanelOpen())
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
