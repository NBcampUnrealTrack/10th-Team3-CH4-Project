#include "NetworkTestGameMode.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "NetworkTestCharacter.h"
#include "NetworkTestGameState.h"
#include "NetworkTestPlayerController.h"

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
