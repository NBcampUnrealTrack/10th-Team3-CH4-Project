#include "NetworkTestPlayerController.h"

#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NetworkTestGameMode.h"
#include "NetworkTestGameState.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOGameMode.h"
#include "GameMode/SOMatchPlayerState.h"
#include "NetworkTestTarget.h"
#include "NetworkTestSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "NetworkTestPauseMenu.h"
#include "NetworkTestVoiceTalker.h"
#include "HAL/IConsoleManager.h"

void ANetworkTestPlayerController::SetVoiceSensitivity(float Value)
{
	VoiceSensitivity = FMath::Clamp(Value, 0.0f, 1.0f);
	const float Threshold = FMath::Lerp(0.16f, 0.0f, VoiceSensitivity);
	for (const TCHAR* Name : { TEXT("voice.SilenceDetectionThreshold"), TEXT("voice.MicNoiseGateThreshold") })
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(Threshold, ECVF_SetByGameSetting);
		}
	}
}

void ANetworkTestPlayerController::SetRemoteVoiceVolume(float Value)
{
	RemoteVoiceVolume = FMath::Clamp(Value, 0.0f, 2.0f);
	const AGameStateBase* State = GetWorld()->GetGameState();
	if (!State)
	{
		return;
	}
	for (APlayerState* PS : State->PlayerArray)
	{
		if (IsValid(PS) && PS != PlayerState && PS->GetUniqueId().IsValid())
		{
			UVOIPTalker* Existing = UVOIPStatics::GetVOIPTalkerForPlayer(PS->GetUniqueId());
			if (!Existing)
			{
				UNetworkTestVoiceTalker* Talker = NewObject<UNetworkTestVoiceTalker>(PS);
				Talker->RegisterComponent();
				Talker->RegisterWithPlayerState(PS);
				VoiceTalkers.Add(Talker);
				Existing = Talker;
			}
			if (UNetworkTestVoiceTalker* Talker = Cast<UNetworkTestVoiceTalker>(Existing))
			{
				Talker->SetPlaybackVolume(RemoteVoiceVolume);
			}
		}
	}
}

bool ANetworkTestPlayerController::IsGameMenuOpen() const
{
	return GameMenu && GameMenu->IsInViewport();
}

void ANetworkTestPlayerController::ToggleGameMenu()
{
	if (!IsLocalController() || GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->IsLeaving())
	{
		return;
	}
	if (GameMenu && GameMenu->IsInViewport())
	{
		GameMenu->RemoveFromParent();
		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;
		SetIgnoreMoveInput(false);
		SetIgnoreLookInput(false);
		if (GetPawn() && IsPlayerMovementAllowed())
		{
			GetPawn()->EnableInput(this);
		}
		return;
	}
	if (!bVoiceActivationEnabled)
	{
		NetworkTestStopVoice();
	}
	if (!GameMenu)
	{
		GameMenu = CreateWidget<UNetworkTestPauseMenu>(this);
	}
	GameMenu->AddToViewport(100);
	FInputModeUIOnly Input;
	Input.SetWidgetToFocus(GameMenu->TakeWidget());
	SetInputMode(Input);
	bShowMouseCursor = true;
	SetIgnoreMoveInput(true);
	SetIgnoreLookInput(true);
	if (GetPawn())
	{
		GetPawn()->DisableInput(this);
		GetPawn()->ConsumeMovementInputVector();
	}
}

void ANetworkTestPlayerController::ClientRestart_Implementation(APawn* NewPawn)
{
	Super::ClientRestart_Implementation(NewPawn);
	RefreshPlayerMovementGate();
}

void ANetworkTestPlayerController::RefreshPlayerMovementGate()
{
	ASOPlayerCharacter* PlayerCharacter = Cast<ASOPlayerCharacter>(GetPawn());
	if (!IsLocalController() || !PlayerCharacter)
	{
		return;
	}
	const bool bReady = IsPlayerMovementAllowed();
	if (GatedPawn.Get() == PlayerCharacter && bPlayerMovementUnlocked == bReady)
	{
		return;
	}
	GatedPawn = PlayerCharacter;
	bPlayerMovementUnlocked = bReady;
	if (bReady)
	{
		if (!GameMenu || !GameMenu->IsInViewport())
		{
			PlayerCharacter->EnableInput(this);
		}
		PlayerCharacter->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	}
	else
	{
		PlayerCharacter->DisableInput(this);
		PlayerCharacter->GetCharacterMovement()->DisableMovement();
	}
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST PlayerMovementGate Enabled=%d Pawn=%s"), bReady, *PlayerCharacter->GetClass()->GetName());
}

void ANetworkTestPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ThisClass::ToggleGameMenu);
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &ThisClass::NetworkTestStartVoice);
	InputComponent->BindKey(EKeys::V, IE_Released, this, &ThisClass::ReleaseVoiceKey);
	InputComponent->BindKey(EKeys::B, IE_Pressed, this, &ThisClass::NetworkTestToggleVoiceMode);
}

void ANetworkTestPlayerController::NetworkTestStartVoice()
{
	if (IsLocalController() && !bVoiceActivationEnabled && !GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->IsLeaving())
	{
		// Same OSS voice path as Advanced Sessions Start Networked Voice.
		// 테스트 코드 작성 필요: 두 Steam 계정의 패키지에서 실제 양방향 송수신을 확인한다.
		StartTalking();
	}
}

void ANetworkTestPlayerController::NetworkTestStopVoice()
{
	if (IsLocalController())
	{
		bVoiceActivationEnabled = false;
		StopTalking();
	}
}

void ANetworkTestPlayerController::ReleaseVoiceKey()
{
	if (!bVoiceActivationEnabled)
	{
		NetworkTestStopVoice();
	}
}

void ANetworkTestPlayerController::NetworkTestToggleVoiceMode()
{
	if (!IsLocalController() || GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->IsLeaving())
	{
		return;
	}
	if (bVoiceActivationEnabled)
	{
		NetworkTestStopVoice();
		return;
	}
	bVoiceActivationEnabled = true;
	// Keep capture enabled so the Windows voice silence detector can gate the audio.
	StartTalking();
}

void ANetworkTestPlayerController::BeginPlay()
{
	Super::BeginPlay();
	// Only the owning local controller reports this world's view. The host's
	// server-side remote controller must not be mistaken for a second client.
	if (IsLocalController())
	{
		GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->BindWindowClose();
		SetVoiceSensitivity(VoiceSensitivity);
		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;
		GetWorldTimerManager().SetTimer(ReportTimer, this,
			&ANetworkTestPlayerController::ReportConnection, 0.25f, true);
	}
}

void ANetworkTestPlayerController::NetworkTestLeaveSession()
{
	if (IsLocalController())
	{
		NetworkTestStopVoice();
		GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->LeaveSession();
	}
}

void ANetworkTestPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UNetworkTestVoiceTalker* Talker : VoiceTalkers)
	{
		if (IsValid(Talker))
		{
			Talker->DestroyComponent();
		}
	}
	VoiceTalkers.Reset();
	if (GameMenu)
	{
		GameMenu->RemoveFromParent();
	}
	NetworkTestStopVoice();
	GetWorldTimerManager().ClearTimer(ReportTimer);
	Super::EndPlay(EndPlayReason);
}

FString ANetworkTestPlayerController::DescribeConnection() const
{
	const AGameStateBase* State = GetWorld()->GetGameState();
	TArray<FString> Entries;
	int32 PawnCount = 0;
	if (State)
	{
		for (const APlayerState* PS : State->PlayerArray)
		{
			if (!IsValid(PS) || PS->IsInactive())
			{
				continue;
			}
			const APawn* ObservedPawn = PS->GetPawn();
			const bool bLinked = IsValid(ObservedPawn) && ObservedPawn->GetPlayerState() == PS;
			PawnCount += bLinked ? 1 : 0;
			Entries.Add(FString::Printf(TEXT("%d:%s:%s"), PS->GetPlayerId(),
				*PS->GetPlayerName(), bLinked ? TEXT("Pawn") : TEXT("Pending")));
		}
	}
	Entries.Sort();
	const APawn* OwnPawn = GetPawn();
	const bool bOwnerChain = IsValid(OwnPawn) && PlayerState
		&& OwnPawn->GetController() == this && OwnPawn->GetOwner() == this
		&& OwnPawn->GetPlayerState() == PlayerState && PlayerState->GetOwner() == this;
	const TCHAR* Mode = GetNetMode() == NM_ListenServer ? TEXT("ListenServer")
		: GetNetMode() == NM_Client ? TEXT("Client") : TEXT("Other");
	return FString::Printf(TEXT("Mode=%s LocalId=%d Players=%d Pawns=%d OwnerChain=%d Roster=[%s]"),
		Mode, PlayerState ? PlayerState->GetPlayerId() : INDEX_NONE,
		Entries.Num(), PawnCount, bOwnerChain ? 1 : 0, *FString::Join(Entries, TEXT(",")));
}

void ANetworkTestPlayerController::ReportConnection()
{
	if (!GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->IsLeaving())
	{
		SetRemoteVoiceVolume(RemoteVoiceVolume);
	}
	RefreshPlayerMovementGate();
	if (!bAppliedTestName && PlayerState && GetPawn())
	{
		// Optional runner identity. SetName uses the engine's owned ServerChangeName
		// RPC, so role-exchange checks also observe a real owner->server->peer path.
		FString TestName;
		if (FParse::Value(FCommandLine::Get(), TEXT("NetworkTestPeer="), TestName)
			&& (TestName == TEXT("PeerA") || TestName == TEXT("PeerB") || TestName == TEXT("Overflow")))
		{
			SetName(TestName);
		}
		bAppliedTestName = true;
	}
	RunAuthorityProbe();
	CheckInitialData();
	const FString Snapshot = DescribeConnection();
	if (Snapshot != LastSnapshot)
	{
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST Snapshot %s"), *Snapshot);
		LastSnapshot = Snapshot;
	}
}

void ANetworkTestPlayerController::ServerConfirmInitialData_Implementation(
	FGuid RoundId, int32 Generation, APawn* ObservedPawn)
{
	if (ANetworkTestGameMode* Mode = GetWorld()->GetAuthGameMode<ANetworkTestGameMode>())
	{
		Mode->ConfirmInitialData(this, RoundId, Generation, ObservedPawn);
	}
}

ANetworkTestTarget* ANetworkTestPlayerController::FindTestTarget(int32 TargetIndex) const
{
	for (TActorIterator<ANetworkTestTarget> It(GetWorld()); It; ++It)
	{
		if (IsValid(*It) && It->GetActivation().TargetIndex == TargetIndex)
		{
			return *It;
		}
	}
	return nullptr;
}

void ANetworkTestPlayerController::NetworkTestActivate()
{
	const ANetworkTestGameState* State = GetWorld()->GetGameState<ANetworkTestGameState>();
	if (IsLocalController() && State)
	{
		const FNetworkTestReadinessSnapshot& Snapshot = State->GetReadiness();
		ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, GetPawn(), FindTestTarget(0), 0);
	}
}

void ANetworkTestPlayerController::ServerTryActivateTestTarget_Implementation(FGuid RoundId,
	int32 Generation, APawn* ClaimedPawn, AActor* TargetActor, int32 RequestIndex)
{
	if (ANetworkTestGameMode* Mode = GetWorld()->GetAuthGameMode<ANetworkTestGameMode>())
	{
		// Identity is this owning controller, never a client-supplied player ID.
		const FName Result = Mode->TryActivateTestTarget(this, RoundId, Generation,
			ClaimedPawn, TargetActor, RequestIndex);
		ClientTestActivationResult(RequestIndex, Result);
	}
}

void ANetworkTestPlayerController::ClientTestActivationResult_Implementation(int32 RequestIndex, FName Result)
{
	LastTestAction = FString::Printf(TEXT("MOCK action: %s"), *Result.ToString());
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST ActionResult Request=%d Result=%s"),
		RequestIndex, *Result.ToString());
}

void ANetworkTestPlayerController::RunAuthorityProbe()
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("NetworkTestAuthority")) || bSentAuthorityProbe)
	{
		return;
	}
	const ANetworkTestGameState* State = GetWorld()->GetGameState<ANetworkTestGameState>();
	ANetworkTestTarget* Near = FindTestTarget(0);
	ANetworkTestTarget* Far = FindTestTarget(1);
	if (!State || !State->GetReadiness().RoundId.IsValid() || !GetPawn() || !Near || !Far)
	{
		return;
	}
	if (ANetworkTestTarget* Disposable = FindTestTarget(2))
	{
		RetiringTarget = Disposable;
		bObservedRetiringTarget = true;
	}
	const FNetworkTestReadinessSnapshot& Snapshot = State->GetReadiness();
	if (!Snapshot.bStarted)
	{
		if (!bSentEarlyAction)
		{
			bSentEarlyAction = true;
			ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, GetPawn(), Near, 1);
		}
		return;
	}
	if (!bObservedRetiringTarget || RetiringTarget.IsValid())
	{
		return;
	}
	APawn* OtherPawn = nullptr;
	for (APlayerState* PS : State->PlayerArray)
	{
		if (IsValid(PS) && PS != PlayerState && IsValid(PS->GetPawn()))
		{
			OtherPawn = PS->GetPawn();
		}
	}
	if (!OtherPawn)
	{
		return;
	}
	bSentAuthorityProbe = true;
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST RetiredTargetObserved Mock=1"));
	ServerTryActivateTestTarget(FGuid::NewGuid(), Snapshot.Generation, GetPawn(), Near, 2);
	ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation - 1, GetPawn(), Near, 3);
	ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, OtherPawn, Near, 4);
	ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, GetPawn(), nullptr, 5);
	ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, GetPawn(), GetPawn(), 6);
	ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, GetPawn(), Far, 7);
	// A destroyed actor resolves to null here, as it can on a delayed network request.
	ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, GetPawn(), RetiringTarget.Get(), 8);
	FString Winner;
	FParse::Value(FCommandLine::Get(), TEXT("NetworkTestAuthorityWinner="), Winner);
	const bool bSendValid = Winner == TEXT("Race")
		|| (Winner == TEXT("Host") && HasAuthority())
		|| (Winner == TEXT("Client") && !HasAuthority());
	if (bSendValid)
	{
		// Bounded duplicate requests. RequestIndex is diagnostic, not an idempotency key.
		for (int32 Index = 0; Index < 10; ++Index)
		{
			ServerTryActivateTestTarget(Snapshot.RoundId, Snapshot.Generation, GetPawn(), Near, 100);
		}
	}
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST AuthorityProbeSent ValidRequests=%d Mock=1"), bSendValid ? 10 : 0);
}

bool ANetworkTestPlayerController::IsPlayerMovementAllowed() const
{
	if (const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>())
	{
		const ASOMatchPlayerState* PS = GetPlayerState<ASOMatchPlayerState>();
		return State->GetMatchPhase() == ESOMatchPhase::InProgress && PS && !PS->IsDead();
	}
	const ANetworkTestGameState* State = GetWorld()->GetGameState<ANetworkTestGameState>();
	return State && State->GetReadiness().bStarted;
}

void ANetworkTestPlayerController::ServerConfirmMatchReady_Implementation(int32 MatchId, int32 Generation, APawn* ObservedPawn)
{
	if (ASOGameMode* Mode = GetWorld()->GetAuthGameMode<ASOGameMode>())
	{
		Mode->ConfirmClientReady(this, MatchId, Generation, ObservedPawn);
	}
}

void ANetworkTestPlayerController::CheckMatchInitialData()
{
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	if (!IsLocalController() || !State)
	{
		return;
	}
	const FSOMatchReadiness& Ready = State->GetReadiness();
	const FString Snapshot = FString::Printf(TEXT("Match=%d Phase=%s Generation=%d Players=%d Ready=%d Required=%d Start=%.3f"),
		State->GetMatchId(), *State->GetMatchState().ToString(), Ready.Generation, Ready.Players,
		Ready.ReadyPlayers, Ready.RequiredPlayers, State->GetMatchStartTime());
	if (Snapshot != LastMatchSnapshot)
	{
		LastMatchSnapshot = Snapshot;
		UE_LOG(LogNetworkTest, Display, TEXT("MATCH_NET %s"), *Snapshot);
	}
	if (State->GetMatchPhase() != ESOMatchPhase::WaitingToStart || State->GetMatchId() <= 0
		|| Ready.Generation <= 0 || Ready.Players != Ready.RequiredPlayers
		|| State->PlayerArray.Num() != Ready.RequiredPlayers || !IsValid(GetPawn())
		|| !IsValid(PlayerState) || GetPawn()->GetController() != this || GetPawn()->GetOwner() != this
		|| GetPawn()->GetPlayerState() != PlayerState || PlayerState->GetOwner() != this)
	{
		return;
	}
	for (const APlayerState* PS : State->PlayerArray)
	{
		if (!IsValid(PS) || PS->IsInactive() || PS->IsOnlyASpectator() || !IsValid(PS->GetPawn())
			|| PS->GetPawn()->GetPlayerState() != PS)
		{
			return;
		}
	}
	if (ObservedMatchId != State->GetMatchId() || ObservedGeneration != Ready.Generation || InitialPawn.Get() != GetPawn())
	{
		ObservedMatchId = State->GetMatchId();
		ObservedGeneration = Ready.Generation;
		InitialPawn = GetPawn();
		ObservedAt = GetWorld()->GetTimeSeconds();
		bSentInitialData = false;
	}
	if (bSentInitialData || bRequestedTestDisconnect)
	{
		return;
	}
	const TCHAR* CommandLine = FCommandLine::Get();
	if (FParse::Param(CommandLine, TEXT("NetworkTestDisconnectBeforeReady")))
	{
		if (GetWorld()->GetTimeSeconds() - ObservedAt >= 2.0)
		{
			bRequestedTestDisconnect = true;
			ConsoleCommand(TEXT("disconnect"));
		}
		return;
	}
	float Delay = 0;
	FParse::Value(CommandLine, TEXT("NetworkTestReadyDelay="), Delay);
	if (FParse::Param(CommandLine, TEXT("NetworkTestHoldReady"))
		|| GetWorld()->GetTimeSeconds() - ObservedAt < FMath::Clamp(Delay, 0.f, 60.f))
	{
		return;
	}
	bSentInitialData = true;
	if (FParse::Param(CommandLine, TEXT("NetworkTestInvalidReady")))
	{
		ServerConfirmMatchReady(ObservedMatchId - 1, ObservedGeneration, GetPawn());
		ServerConfirmMatchReady(ObservedMatchId, ObservedGeneration - 1, GetPawn());
		ServerConfirmMatchReady(ObservedMatchId, ObservedGeneration, nullptr);
	}
	int32 Burst = 1;
	FParse::Value(CommandLine, TEXT("NetworkTestReadyBurst="), Burst);
	for (int32 Index = 0; Index < FMath::Clamp(Burst, 1, 10); ++Index)
	{
		ServerConfirmMatchReady(ObservedMatchId, ObservedGeneration, GetPawn());
	}
}

void ANetworkTestPlayerController::CheckInitialData()
{
	if (GetWorld()->GetGameState<ASOGameState>())
	{
		CheckMatchInitialData();
		return;
	}
	const ANetworkTestGameState* State = GetWorld()->GetGameState<ANetworkTestGameState>();
	if (!IsLocalController() || !State || !State->GetReadiness().RoundId.IsValid())
	{
		return;
	}
	const FNetworkTestReadinessSnapshot& Snapshot = State->GetReadiness();
	if (Snapshot.PlayerCount != 2 || State->PlayerArray.Num() != 2 || !IsValid(GetPawn())
		|| !IsValid(PlayerState) || GetPawn()->GetController() != this
		|| GetPawn()->GetOwner() != this || PlayerState->GetOwner() != this
		|| GetPawn()->GetPlayerState() != PlayerState)
	{
		return;
	}
	for (const APlayerState* PS : State->PlayerArray)
	{
		if (!IsValid(PS) || PS->IsInactive() || !IsValid(PS->GetPawn())
			|| PS->GetPawn()->GetPlayerState() != PS)
		{
			return;
		}
	}
	// Every readiness generation and pawn identity requires a fresh observation.
	if (ObservedRoundId != Snapshot.RoundId || ObservedGeneration != Snapshot.Generation
		|| InitialPawn.Get() != GetPawn())
	{
		ObservedRoundId = Snapshot.RoundId;
		ObservedGeneration = Snapshot.Generation;
		InitialPawn = GetPawn();
		ObservedAt = GetWorld()->GetTimeSeconds();
		bSentInitialData = false;
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST InitialDataObserved Generation=%d Mock=1"),
			ObservedGeneration);
	}
	if (bSentInitialData || bRequestedTestDisconnect)
	{
		return;
	}
	// These fault-injection options exist only on NetworkTestPlayerController.
	const TCHAR* CommandLine = FCommandLine::Get();
	if (FParse::Param(CommandLine, TEXT("NetworkTestDisconnectBeforeReady")))
	{
		if (GetWorld()->GetTimeSeconds() - ObservedAt >= 2.0)
		{
			bRequestedTestDisconnect = true;
			UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST DisconnectBeforeReady"));
			ConsoleCommand(TEXT("disconnect"));
		}
		return;
	}
	if (FParse::Param(CommandLine, TEXT("NetworkTestHoldReady")))
	{
		return;
	}
	float Delay = 0.0f;
	FParse::Value(CommandLine, TEXT("NetworkTestReadyDelay="), Delay);
	if (GetWorld()->GetTimeSeconds() - ObservedAt < FMath::Clamp(Delay, 0.0f, 60.0f))
	{
		return;
	}
	bSentInitialData = true;
	if (FParse::Param(CommandLine, TEXT("NetworkTestInvalidReady")))
	{
		ServerConfirmInitialData(FGuid::NewGuid(), ObservedGeneration, GetPawn());
		ServerConfirmInitialData(ObservedRoundId, ObservedGeneration - 1, GetPawn());
		ServerConfirmInitialData(ObservedRoundId, ObservedGeneration, nullptr);
	}
	int32 Burst = 1;
	FParse::Value(CommandLine, TEXT("NetworkTestReadyBurst="), Burst);
	Burst = FMath::Clamp(Burst, 1, 10);
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST InitialDataSend Generation=%d Burst=%d Mock=1"),
		ObservedGeneration, Burst);
	// A bounded burst tests semantic deduplication, not a per-tick RPC retry loop.
	for (int32 Index = 0; Index < Burst; ++Index)
	{
		ServerConfirmInitialData(ObservedRoundId, ObservedGeneration, GetPawn());
	}
}

FString ANetworkTestPlayerController::DescribeReadiness() const
{
	if (const ASOGameState* Match = GetWorld()->GetGameState<ASOGameState>())
	{
		const FSOMatchReadiness& Ready = Match->GetReadiness();
		return FString::Printf(TEXT("Match=%d Phase=%s Ready=%d/%d Generation=%d Time=%.1f"),
			Match->GetMatchId(), *Match->GetMatchState().ToString(), Ready.ReadyPlayers, Ready.RequiredPlayers,
			Ready.Generation, Match->GetMatchTime());
	}
	const ANetworkTestGameState* State = GetWorld()->GetGameState<ANetworkTestGameState>();
	if (!State)
	{
		return TEXT("MOCK readiness: waiting for GameState");
	}
	const FNetworkTestReadinessSnapshot& Snapshot = State->GetReadiness();
	return FString::Printf(TEXT("MOCK readiness: %d/2 | Generation=%d | %s | Starts=%d"),
		Snapshot.ReadyCount, Snapshot.Generation,
		Snapshot.bStarted ? TEXT("Started") : TEXT("Waiting - movement locked"), Snapshot.StartCount);
}

void ANetworkTestHUD::DrawHUD()
{
	Super::DrawHUD();
	if (const ANetworkTestPlayerController* PC = Cast<ANetworkTestPlayerController>(GetOwningPlayerController()))
	{
		DrawText(GetWorld()->GetGameState<ASOGameState>() ? TEXT("STICK ON - MATCH NETWORK TEST")
			: TEXT("NETWORK TEST - MOCK initialization, no gameplay/inventory"), FLinearColor::Yellow, 20, 20);
		DrawText(PC->DescribeConnection(), FLinearColor::White, 20, 45);
		DrawText(TEXT("WASD: move | Mouse: turn | Space: jump"), FLinearColor::White, 20, 70);
		DrawText(PC->DescribeReadiness(), FLinearColor::Yellow, 20, 95);
		DrawText(PC->GetLastTestAction(), FLinearColor::White, 20, 120);
		DrawText(PC->IsVoiceActivationEnabled()
			? TEXT("Voice activation ON | B: return to push-to-talk")
			: TEXT("Push-to-talk | Hold V: talk | B: enable voice activation"),
			FLinearColor::White, 20, 145);
	}
}
