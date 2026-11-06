#include "GameMode/SOGameMode.h"

#include "Data/SOLevelBalanceRow.h"
#include "GameFramework/Pawn.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "GameMode/SOMatchState.h"
#include "Resource/SOResourceSpawnerComponent.h"
#include "SOLogChannels.h"

ASOGameMode::ASOGameMode()
{
	GameStateClass = ASOGameState::StaticClass();
	PlayerStateClass = ASOMatchPlayerState::StaticClass();
	bDelayedStart = true;

	ResourceSpawner = CreateDefaultSubobject<USOResourceSpawnerComponent>(TEXT("ResourceSpawner"));
}

void ASOGameMode::StartMatch()
{
	if (HasMatchStarted())
	{
		UE_LOG(LogSOMatch, Log, TEXT("StartMatch ignored: match %d already started"), GetMatchId());
		return;
	}

	const FSOLevelBalanceRow* BalanceRow = GetBalance();
	if (!BalanceRow)
	{
		UE_LOG(LogSOMatch, Warning, TEXT("StartMatch ignored: no balance row"));
		return;
	}

	// todo 자원 데이터 들어오면 배치 실패 시에도 시작 막기
	if (GetNumPlayers() < BalanceRow->RequiredPlayerCount)
	{
		UE_LOG(LogSOMatch, Warning, TEXT("StartMatch ignored: %d/%d players"), GetNumPlayers(), BalanceRow->RequiredPlayerCount);
		return;
	}

	Super::StartMatch();
}

bool ASOGameMode::KillPlayer(APlayerState* PlayerState, int32 MatchId)
{
	ASOMatchPlayerState* MatchPlayerState = Cast<ASOMatchPlayerState>(PlayerState);
	if (!MatchPlayerState || !IsCurrentMatch(MatchId, TEXT("KillPlayer")))
	{
		return false;
	}

	if (GetMatchState() != MatchState::InProgress)
	{
		UE_LOG(LogSOMatch, Log, TEXT("KillPlayer ignored in %s"), *GetMatchState().ToString());
		return false;
	}

	if (MatchPlayerState->IsDead())
	{
		UE_LOG(LogSOMatch, Log, TEXT("%s already dead"), *MatchPlayerState->GetPlayerName());
		return false;
	}

	MatchPlayerState->SetDead(true);
	const int32 AliveCount = GetSOGameState()->GetAlivePlayerCount();
	UE_LOG(LogSOMatch, Log, TEXT("%s died, %d alive"), *MatchPlayerState->GetPlayerName(), AliveCount);

	OnPlayerDied.Broadcast(MatchPlayerState, MatchId);

	if (AliveCount == 0)
	{
		SetMatchState(SOMatchState::FailResult);
		UE_LOG(LogSOMatch, Log, TEXT("Match %d failed"), MatchId);
		OnMatchFailed.Broadcast(MatchId);
	}
	return true;
}

bool ASOGameMode::TryClearMatch(APawn* Activator, int32 MatchId)
{
	if (!IsCurrentMatch(MatchId, TEXT("TryClearMatch")))
	{
		return false;
	}

	if (GetMatchState() != MatchState::InProgress)
	{
		UE_LOG(LogSOMatch, Log, TEXT("TryClearMatch ignored in %s"), *GetMatchState().ToString());
		return false;
	}

	ASOMatchPlayerState* MatchPlayerState = Activator ? Activator->GetPlayerState<ASOMatchPlayerState>() : nullptr;
	if (!MatchPlayerState || MatchPlayerState->IsDead())
	{
		UE_LOG(LogSOMatch, Log, TEXT("TryClearMatch ignored: %s can't clear"), *GetNameSafe(Activator));
		return false;
	}

	ASOGameState* SOGameState = GetSOGameState();
	SOGameState->SetClearTime(SOGameState->GetMatchTime());
	SetMatchState(SOMatchState::ClearCinematic);

	UE_LOG(LogSOMatch, Log, TEXT("Match %d cleared by %s (%.1fs)"), MatchId, *MatchPlayerState->GetPlayerName(), SOGameState->GetClearTime());
	OnMatchCleared.Broadcast(MatchPlayerState, MatchId);
	return true;
}

bool ASOGameMode::EndCinematic(int32 MatchId)
{
	if (!IsCurrentMatch(MatchId, TEXT("EndCinematic")) || GetMatchState() != SOMatchState::ClearCinematic)
	{
		return false;
	}

	SetMatchState(SOMatchState::ClearResult);
	UE_LOG(LogSOMatch, Log, TEXT("Match %d clear result"), MatchId);
	return true;
}

bool ASOGameMode::RetryMatch(int32 MatchId)
{
	if (!IsCurrentMatch(MatchId, TEXT("RetryMatch")))
	{
		return false;
	}

	if (GetMatchState() != SOMatchState::FailResult)
	{
		UE_LOG(LogSOMatch, Log, TEXT("RetryMatch ignored in %s"), *GetMatchState().ToString());
		return false;
	}

	const int32 NewMatchId = MatchId + 1;
	UE_LOG(LogSOMatch, Log, TEXT("Reset for match %d"), NewMatchId);

	ResourceSpawner->ClearResources();
	ResetLevel();
	GetSOGameState()->SetMatchId(NewMatchId);
	OnMatchReset.Broadcast(NewMatchId);

	SetMatchState(MatchState::WaitingToStart);
	return true;
}

bool ASOGameMode::AddRescue(APlayerState* Rescuer, int32 RescueId, int32 MatchId)
{
	ASOMatchPlayerState* MatchPlayerState = Cast<ASOMatchPlayerState>(Rescuer);
	if (!MatchPlayerState || !IsCurrentMatch(MatchId, TEXT("AddRescue")))
	{
		return false;
	}

	if (GetMatchState() != MatchState::InProgress && GetMatchState() != SOMatchState::ClearCinematic)
	{
		return false;
	}

	if (MatchPlayerState->IsDead())
	{
		UE_LOG(LogSOMatch, Log, TEXT("Rescue %d ignored: %s is dead"), RescueId, *MatchPlayerState->GetPlayerName());
		return false;
	}

	if (RescueIds.Contains(RescueId))
	{
		UE_LOG(LogSOMatch, Log, TEXT("Rescue %d already added"), RescueId);
		return false;
	}

	RescueIds.Add(RescueId);
	MatchPlayerState->AddRescue();
	UE_LOG(LogSOMatch, Log, TEXT("Rescue %d by %s (%d)"), RescueId, *MatchPlayerState->GetPlayerName(), MatchPlayerState->GetRescueCount());
	return true;
}

int32 ASOGameMode::GetMatchId() const
{
	const ASOGameState* SOGameState = GetSOGameState();
	return SOGameState ? SOGameState->GetMatchId() : INDEX_NONE;
}

void ASOGameMode::OnMatchStateSet()
{
	// 시작 알림을 받는 쪽이 시작 시각을 읽을 수 있게 Super보다 먼저 기록
	if (ASOGameState* SOGameState = GetSOGameState())
	{
		if (MatchState == MatchState::WaitingToStart)
		{
			SOGameState->ResetTimes();
		}
		else if (MatchState == MatchState::InProgress)
		{
			SOGameState->SetMatchStartTime(SOGameState->GetServerWorldTimeSeconds());
		}
		else
		{
			SOGameState->SetMatchEndTime(SOGameState->GetServerWorldTimeSeconds());
		}
	}

	Super::OnMatchStateSet();
}

void ASOGameMode::HandleMatchIsWaitingToStart()
{
	Super::HandleMatchIsWaitingToStart();

	ASOGameState* SOGameState = GetSOGameState();
	if (SOGameState->GetMatchId() == 0)
	{
		SOGameState->SetMatchId(1);
	}

	RescueIds.Reset();

	const int32 MatchId = SOGameState->GetMatchId();
	const FSOLevelBalanceRow* BalanceRow = GetBalance();
	ResourceSpawner->SpawnResources(MatchId, BalanceRow ? BalanceRow->TotalResourceCount : 0);
	OnResourcesSpawned.Broadcast(ResourceSpawner->GetResources(), MatchId);

	UE_LOG(LogSOMatch, Log, TEXT("Match %d waiting"), MatchId);
}

void ASOGameMode::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();

	const int32 MatchId = GetMatchId();
	const FSOLevelBalanceRow* BalanceRow = GetBalance();
	const int32 BondCount = BalanceRow ? BalanceRow->StartingBondCount : 1;

	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		if (!PlayerState || PlayerState->IsOnlyASpectator())
		{
			continue;
		}

		UE_LOG(LogSOMatch, Log, TEXT("%s gets %d bonds"), *PlayerState->GetPlayerName(), BondCount);
		OnStartingItemsGiven.Broadcast(PlayerState, BondCount, MatchId);
	}

	UE_LOG(LogSOMatch, Log, TEXT("Match %d started"), MatchId);
	OnMatchStarted.Broadcast(MatchId);
}

bool ASOGameMode::ShouldSpawnAtStartSpot(AController* Player)
{
	// 접속 때 정해 둔 지점은 둘이 겹칠 수 있어 매번 빈 자리 다시 고름
	return false;
}

const FSOLevelBalanceRow* ASOGameMode::GetBalance() const
{
	return Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOGameMode"));
}

ASOGameState* ASOGameMode::GetSOGameState() const
{
	return GetGameState<ASOGameState>();
}

bool ASOGameMode::IsCurrentMatch(int32 MatchId, const TCHAR* Context) const
{
	const int32 CurrentMatchId = GetMatchId();
	if (MatchId != CurrentMatchId)
	{
		UE_LOG(LogSOMatch, Log, TEXT("%s ignored: match %d, current %d"), Context, MatchId, CurrentMatchId);
		return false;
	}
	return true;
}
