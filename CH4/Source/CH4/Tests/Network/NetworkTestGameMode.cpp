#include "NetworkTestGameMode.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NetworkTestCharacter.h"
#include "NetworkTestGameState.h"
#include "NetworkTestPlayerController.h"
#include "NetworkTestTarget.h"
#include "TimerManager.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Character/SOPlayerCharacter.h"

void ANetworkTestGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);
	const ANetworkTestGameState* State = GetGameState<ANetworkTestGameState>();
	if (NewPlayer && State && !State->GetReadiness().bStarted)
	{
		if (ASOPlayerCharacter* Character = Cast<ASOPlayerCharacter>(NewPlayer->GetPawn()))
		{
			Character->GetCharacterMovement()->DisableMovement();
		}
	}
}

DEFINE_LOG_CATEGORY(LogNetworkTest);

// todo: 팀 회의에서 네트워크 테스트 진단 로그의 유지 범위와 출시 빌드 제외 방식을 확인한다.

ANetworkTestGameMode::ANetworkTestGameMode()
{
	DefaultPawnClass = ANetworkTestCharacter::StaticClass();
	PlayerControllerClass = ANetworkTestPlayerController::StaticClass();
	GameStateClass = ANetworkTestGameState::StaticClass();
	PlayerStateClass = APlayerState::StaticClass();
	HUDClass = ANetworkTestHUD::StaticClass();
	bUseSeamlessTravel = false;
}

void ANetworkTestGameMode::InitGameState()
{
	Super::InitGameState();
	ANetworkTestGameState* State = GetGameState<ANetworkTestGameState>();
	State->Readiness.RoundId = FGuid::NewGuid();
	State->Readiness.Generation = 1;
	State->PublishReadiness();
}

void ANetworkTestGameMode::InvalidateReadiness()
{
	ANetworkTestGameState* State = GetGameState<ANetworkTestGameState>();
	State->Readiness.PlayerCount = Participants.Num();
	if (!State->Readiness.bStarted)
	{
		++State->Readiness.Generation;
		ReadyPlayers.Empty();
		State->Readiness.ReadyCount = 0;
	}
	State->PublishReadiness();
}

void ANetworkTestGameMode::BeginPlay()
{
	Super::BeginPlay();
	if (!bSpawnTestTargets)
	{
		return;
	}
	// Fixed geometry for L_NetworkTest only: near, out-of-range, and disposable.
	const TArray<FVector> Locations = { FVector(150, 0, 120), FVector(2000, 0, 120), FVector(150, 100, 120) };
	for (int32 Index = 0; Index < Locations.Num(); ++Index)
	{
		ANetworkTestTarget* Target = GetWorld()->SpawnActor<ANetworkTestTarget>(Locations[Index], FRotator::ZeroRotator);
		if (ensure(Target))
		{
			Target->Activation.TargetIndex = Index;
			TestTargets.Add(Target);
			Target->PublishActivation();
		}
	}
}

void ANetworkTestGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(RetireTargetTimer);
	Super::EndPlay(EndPlayReason);
}

void ANetworkTestGameMode::RetireTestTarget()
{
	if (TestTargets.IsValidIndex(2) && IsValid(TestTargets[2]))
	{
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST TargetRetired Index=2 Count=%d"),
			TestTargets[2]->Activation.ActivationCount);
		TestTargets[2]->Destroy();
		TestTargets[2] = nullptr;
	}
}

FName ANetworkTestGameMode::TryActivateTestTarget(APlayerController* Requester, FGuid RoundId,
	int32 Generation, APawn* ClaimedPawn, AActor* TargetActor, int32 RequestIndex)
{
	if (!HasAuthority())
	{
		return TEXT("NoAuthority");
	}
	ANetworkTestTarget* Target = Cast<ANetworkTestTarget>(TargetActor);
	const ANetworkTestGameState* State = GetGameState<ANetworkTestGameState>();
	const FNetworkTestReadinessSnapshot& Readiness = State->GetReadiness();
	const int32 Before = IsValid(Target) ? Target->Activation.ActivationCount : 0;
	FName Result;
	if (Readiness.RoundId != RoundId || Readiness.Generation != Generation)
	{
		Result = TEXT("StaleInitialization");
	}
	else if (!Readiness.bStarted)
	{
		Result = TEXT("NotReady");
	}
	else if (!IsParticipantReady(Requester, ClaimedPawn))
	{
		Result = TEXT("InvalidOwnerOrPawn");
	}
	else if (!IsValid(Target) || Target->GetWorld() != GetWorld() || !TestTargets.Contains(Target))
	{
		Result = TEXT("InvalidTarget");
	}
	else if (FVector::DistSquared(Requester->GetPawn()->GetActorLocation(), Target->GetActorLocation())
		> FMath::Square(350.0f))
	{
		Result = TEXT("OutOfRange");
	}
	else if (Target->Activation.ActivationCount != 0)
	{
		Result = TEXT("AlreadyActivated");
	}
	else
	{
		// The fixture's terminal state provides idempotence; Reliable RPC alone does not.
		Target->Activation.ActivationCount = 1;
		Target->Activation.ActivatorId = Requester->PlayerState->GetPlayerId();
		Target->PublishActivation();
		Result = TEXT("Accepted");
	}
	const int32 After = IsValid(Target) ? Target->Activation.ActivationCount : 0;
	UE_LOG(LogNetworkTest, Display,
		TEXT("NET_TEST Action Player=%d Request=%d Result=%s Before=%d After=%d Mock=1"),
		IsValid(Requester) && Requester->PlayerState ? Requester->PlayerState->GetPlayerId() : INDEX_NONE,
		RequestIndex, *Result.ToString(), Before, After);
	return Result;
}

bool ANetworkTestGameMode::IsParticipantReady(APlayerController* Participant, APawn* ExpectedPawn) const
{
	return IsValid(Participant) && Participants.Contains(Participant)
		&& IsValid(ExpectedPawn) && Participant->GetPawn() == ExpectedPawn
		&& ExpectedPawn->GetController() == Participant && ExpectedPawn->GetOwner() == Participant
		&& IsValid(Participant->PlayerState) && !Participant->PlayerState->IsInactive()
		&& ExpectedPawn->GetPlayerState() == Participant->PlayerState
		&& Participant->PlayerState->GetOwner() == Participant;
}

void ANetworkTestGameMode::ConfirmInitialData(APlayerController* Requester, const FGuid& RoundId,
	int32 Generation, APawn* ObservedPawn)
{
	if (!HasAuthority())
	{
		return;
	}
	ANetworkTestGameState* State = GetGameState<ANetworkTestGameState>();
	FNetworkTestReadinessSnapshot& Snapshot = State->Readiness;
	const TCHAR* Rejection = nullptr;
	if (RoundId != Snapshot.RoundId || Generation != Snapshot.Generation)
	{
		Rejection = TEXT("StaleInitialization");
	}
	else if (!IsParticipantReady(Requester, ObservedPawn))
	{
		Rejection = TEXT("InvalidOwnerOrPawn");
	}
	if (Rejection)
	{
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST ReadyReject Reason=%s Generation=%d"),
			Rejection, Generation);
		return;
	}
	const TWeakObjectPtr<APawn>* PreviousPawn = ReadyPlayers.Find(Requester);
	if (Snapshot.bStarted || (PreviousPawn && PreviousPawn->Get() == ObservedPawn))
	{
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST ReadyDuplicate Generation=%d Starts=%d"),
			Generation, Snapshot.StartCount);
		return;
	}
	ReadyPlayers.Add(Requester, ObservedPawn);
	// Revalidate previously acknowledged pawns at the transition boundary.
	for (auto It = ReadyPlayers.CreateIterator(); It; ++It)
	{
		if (!IsParticipantReady(It.Key().Get(), It.Value().Get()))
		{
			It.RemoveCurrent();
		}
	}
	Snapshot.ReadyCount = ReadyPlayers.Num();
	if (Participants.Num() == Capacity && ReadyPlayers.Num() == Capacity)
	{
		Snapshot.bStarted = true;
		++Snapshot.StartCount;
		Snapshot.ServerStartTime = State->GetServerWorldTimeSeconds();
		for (const TWeakObjectPtr<APlayerController>& Participant : Participants)
		{
			if (Participant.IsValid())
			{
				if (ASOPlayerCharacter* Character = Cast<ASOPlayerCharacter>(Participant->GetPawn()))
				{
					Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
				}
			}
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("NetworkTestAuthority")))
		{
			GetWorldTimerManager().SetTimer(RetireTargetTimer, this,
				&ANetworkTestGameMode::RetireTestTarget, 15.0f, false);
		}
		// todo: 실제 시작/지급은 담당 GameMode·인벤토리 계약 합의 후 연결한다.
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST MockStart Round=%s Generation=%d Starts=%d"),
			*Snapshot.RoundId.ToString(), Generation, Snapshot.StartCount);
	}
	State->PublishReadiness();
}

int32 ANetworkTestGameMode::CountControllers() const
{
	int32 Count = 0;
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (IsValid(It->Get()))
		{
			++Count;
		}
	}
	return Count;
}

FString ANetworkTestGameMode::CheckAdmission(const FString& Options) const
{
	if (UGameplayStatics::GetIntOption(Options, TEXT("SpectatorOnly"), 0) != 0)
	{
		return TEXT("NetworkTestSpectatorsDisabled");
	}
	if (CountControllers() >= Capacity)
	{
		return TEXT("NetworkTestServerFull");
	}
	const ANetworkTestGameState* State = GetGameState<ANetworkTestGameState>();
	// Fixture stays closed after its single start; product reconnect policy is TBD.
	return State && State->GetReadiness().bStarted ? TEXT("NetworkTestRoundStarted") : FString();
}

void ANetworkTestGameMode::PreLogin(const FString& Options, const FString& Address,
	const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (ErrorMessage.IsEmpty())
	{
		ErrorMessage = CheckAdmission(Options);
	}
	if (!ErrorMessage.IsEmpty())
	{
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST Reject Stage=PreLogin Reason=%s Controllers=%d"),
			*ErrorMessage, CountControllers());
	}
}

APlayerController* ANetworkTestGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole,
	const FString& Portal, const FString& Options,
	const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	// PreLogin approval is not a reservation. Recheck at the synchronous creation
	// boundary; an admitted controller counts even before PostLogin/possession.
	ErrorMessage = CheckAdmission(Options);
	if (!ErrorMessage.IsEmpty())
	{
		UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST Reject Stage=Login Reason=%s Controllers=%d"),
			*ErrorMessage, CountControllers());
		return nullptr;
	}
	return Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
}

void ANetworkTestGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	Participants.Add(NewPlayer);
	InvalidateReadiness();
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST Joined Name=%s Id=%d Controllers=%d"),
		*NewPlayer->PlayerState->GetPlayerName(), NewPlayer->PlayerState->GetPlayerId(), CountControllers());
}

void ANetworkTestGameMode::Logout(AController* Exiting)
{
	if (APlayerController* PC = Cast<APlayerController>(Exiting))
	{
		Participants.Remove(PC);
		ReadyPlayers.Remove(PC);
		InvalidateReadiness();
	}
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST Logout Id=%d"),
		Exiting && Exiting->PlayerState ? Exiting->PlayerState->GetPlayerId() : INDEX_NONE);
	Super::Logout(Exiting);
}
