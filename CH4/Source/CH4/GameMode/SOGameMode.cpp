#include "GameMode/SOGameMode.h"

#include "Data/SOLevelBalanceRow.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "GameMode/SOMatchState.h"
#include "Resource/SOResourceSpawnerComponent.h"
#include "SOInventory/SOBackpack.h"
#include "SOInventory/SOInventoryComponent.h"
#include "SOItem/SOPickupItem.h"
#include "SOLogChannels.h"
#include "SOMaterial/SOMaterial.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

int32 ASOGameMode::GetRequiredPlayers() const
{
	const FSOLevelBalanceRow* Row = GetBalance();
	return Row ? FMath::Max(1, Row->RequiredPlayerCount) : 2;
}

int32 ASOGameMode::CountParticipants(const AController* Excluded) const
{
	int32 Count = 0;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (IsValid(It->Get()) && It->Get() != Excluded)
		{
			++Count;
		}
	}
	return Count;
}

FString ASOGameMode::CheckNetworkAdmission(const FString& Options) const
{
	if (!bRequireClientReadiness)
	{
		return FString();
	}
	if (HasMatchStarted() || CountParticipants() >= GetRequiredPlayers())
	{
		return TEXT("NetworkTestServerFull");
	}
	if (UGameplayStatics::ParseOption(Options, TEXT("SpectatorOnly")) == TEXT("1"))
	{
		return TEXT("MatchSpectatorsNotSupported");
	}
	return FString();
}

void ASOGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (ErrorMessage.IsEmpty())
	{
		ErrorMessage = CheckNetworkAdmission(Options);
	}
}

APlayerController* ASOGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
	const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	ErrorMessage = CheckNetworkAdmission(Options);
	if (!ErrorMessage.IsEmpty())
	{
		return nullptr;
	}
	return Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
}

void ASOGameMode::InvalidateClientReadiness(const AController* Excluded)
{
	if (!bRequireClientReadiness || HasMatchStarted() || !GetSOGameState())
	{
		return;
	}
	ReadyClients.Reset();
	FSOMatchReadiness Value = GetSOGameState()->GetReadiness();
	++Value.Generation;
	Value.RequiredPlayers = GetRequiredPlayers();
	Value.Players = CountParticipants(Excluded);
	Value.ReadyPlayers = 0;
	GetSOGameState()->SetReadiness(Value);
}

void ASOGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	InvalidateClientReadiness();
}

void ASOGameMode::Logout(AController* Exiting)
{
	Super::Logout(Exiting);
	InvalidateClientReadiness(Exiting);

	// 남은 사람이 전부 죽어 있으면 실패
	if (GetMatchState() != MatchState::InProgress || !GameState)
	{
		return;
	}

	int32 RemainingCount = 0;
	int32 AliveCount = 0;
	for (const APlayerState* PlayerState : GameState->PlayerArray)
	{
		const ASOMatchPlayerState* MatchPlayerState = Cast<ASOMatchPlayerState>(PlayerState);
		if (!MatchPlayerState || MatchPlayerState->IsOnlyASpectator() || (Exiting && Exiting->PlayerState == PlayerState))
		{
			continue;
		}

		++RemainingCount;
		if (!MatchPlayerState->IsDead())
		{
			++AliveCount;
		}
	}

	if (RemainingCount > 0 && AliveCount == 0)
	{
		FailMatch(GetMatchId());
	}
}

void ASOGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	if (bRequireClientReadiness && GetMatchState() == MatchState::WaitingToStart && !MustSpectate(NewPlayer))
	{
		RestartPlayer(NewPlayer);
		return;
	}
	Super::HandleStartingNewPlayer_Implementation(NewPlayer);

	// 진행 중 입장. 죽었다 재접속한 경우 제외
	const ASOMatchPlayerState* MatchPlayerState = NewPlayer ? NewPlayer->GetPlayerState<ASOMatchPlayerState>() : nullptr;
	if (GetMatchState() == MatchState::InProgress && MatchPlayerState && !MatchPlayerState->IsDead())
	{
		GiveStartingItems(NewPlayer->PlayerState, GetMatchId());
	}
}

bool ASOGameMode::PlayerCanRestart_Implementation(APlayerController* Player)
{
	const ASOMatchPlayerState* MatchPlayerState = Player ? Player->GetPlayerState<ASOMatchPlayerState>() : nullptr;
	if (MatchPlayerState && MatchPlayerState->IsDead())
	{
		return false;
	}
	return Super::PlayerCanRestart_Implementation(Player);
}

void ASOGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);
	if (bRequireClientReadiness && !HasMatchStarted())
	{
		InvalidateClientReadiness();
		if (ACharacter* Character = Cast<ACharacter>(NewPlayer ? NewPlayer->GetPawn() : nullptr))
		{
			Character->GetCharacterMovement()->DisableMovement();
		}
	}
}

bool ASOGameMode::AreClientsReady() const
{
	if (CountParticipants() != GetRequiredPlayers())
	{
		return false;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		const TWeakObjectPtr<APawn>* ReadyPawn = ReadyClients.Find(PC);
		if (!IsValid(PC) || !ReadyPawn || !ReadyPawn->IsValid() || ReadyPawn->Get() != PC->GetPawn()
			|| !PC->PlayerState || PC->PlayerState->IsOnlyASpectator() || PC->PlayerState->IsInactive()
			|| PC->GetPawn()->GetPlayerState() != PC->PlayerState || PC->PlayerState->GetPawn() != PC->GetPawn())
		{
			return false;
		}
	}
	return true;
}

void ASOGameMode::ConfirmClientReady(APlayerController* Requester, int32 MatchId, int32 Generation, APawn* ObservedPawn)
{
	ASOGameState* State = GetSOGameState();
	if (!bRequireClientReadiness || !State || GetMatchState() != MatchState::WaitingToStart
		|| MatchId != GetMatchId() || MatchId <= 0 || Generation != State->GetReadiness().Generation
		|| !IsValid(Requester) || !IsValid(ObservedPawn) || Requester->GetPawn() != ObservedPawn
		|| ObservedPawn->GetController() != Requester || ObservedPawn->GetOwner() != Requester
		|| !Requester->PlayerState || Requester->PlayerState->IsOnlyASpectator()
		|| Requester->PlayerState->IsInactive() || Requester->PlayerState->GetOwner() != Requester
		|| Requester->PlayerState->GetPawn() != ObservedPawn || ObservedPawn->GetPlayerState() != Requester->PlayerState
		|| !State->PlayerArray.Contains(Requester->PlayerState))
	{
		UE_LOG(LogSOMatch, Log, TEXT("MATCH_READY Rejected Match=%d Generation=%d"), MatchId, Generation);
		return;
	}
	if (ReadyClients.FindRef(Requester).Get() == ObservedPawn)
	{
		return;
	}
	ReadyClients.Add(Requester, ObservedPawn);
	FSOMatchReadiness Value = State->GetReadiness();
	Value.Players = CountParticipants();
	Value.ReadyPlayers = ReadyClients.Num();
	State->SetReadiness(Value);
	UE_LOG(LogSOMatch, Log, TEXT("MATCH_READY Accepted Match=%d Generation=%d Ready=%d/%d"), MatchId, Generation, Value.ReadyPlayers, Value.RequiredPlayers);
	if (AreClientsReady())
	{
		StartMatch();
	}
}

ASOGameMode::ASOGameMode()
{
	GameStateClass = ASOGameState::StaticClass();
	PlayerStateClass = ASOMatchPlayerState::StaticClass();
	bDelayedStart = true;

	ResourceSpawner = CreateDefaultSubobject<USOResourceSpawnerComponent>(TEXT("ResourceSpawner"));
}

bool ASOGameMode::ReadyToStartMatch_Implementation()
{
	// 메인 메뉴에서 만든 방만 필요 인원이 입장하면 시작한다.
	// 클라이언트 준비 확인을 쓰는 맵은 기존 ConfirmClientReady 경로를 따른다.
	if (UGameplayStatics::HasOption(OptionsString, TEXT("AutoStartMatch")))
	{
		return !bRequireClientReadiness && GetMatchState() == MatchState::WaitingToStart
			&& GetBalance() && GetNumPlayers() >= GetRequiredPlayers();
	}
	return Super::ReadyToStartMatch_Implementation();
}

void ASOGameMode::StartMatch()
{
	if (bRequireClientReadiness && (GetMatchState() != MatchState::WaitingToStart || !AreClientsReady()))
	{
		return;
	}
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

	StopPawn(MatchPlayerState->GetPawn());
	OnPlayerDied.Broadcast(MatchPlayerState, MatchId);

	if (AliveCount == 0)
	{
		FailMatch(MatchId);
	}
	return true;
}

int32 ASOGameMode::DebugReviveTeammates(APlayerController* Requester, int32 MatchId)
{
#if !UE_BUILD_SHIPPING
	const ASOGameState* State = GetSOGameState();
	const ASOMatchPlayerState* Rescuer = IsValid(Requester) ? Requester->GetPlayerState<ASOMatchPlayerState>() : nullptr;
	const APawn* RescuerPawn = IsValid(Requester) ? Requester->GetPawn() : nullptr;
	if (!HasAuthority() || !State || GetMatchState() != MatchState::InProgress
		|| !IsCurrentMatch(MatchId, TEXT("DebugReviveTeammates"))
		|| !IsValid(Rescuer) || Rescuer->IsDead() || Rescuer->IsOnlyASpectator() || Rescuer->IsInactive()
		|| !State->PlayerArray.Contains(Rescuer) || !IsValid(RescuerPawn)
		|| RescuerPawn->GetController() != Requester || RescuerPawn->GetPlayerState() != Rescuer)
	{
		return 0;
	}

	// 현재 협동 경기의 모든 참가자가 같은 팀이다. 클라이언트가 좌표나 소생 대상을 정하지 않는다.
	const FVector ReviveLocation = RescuerPawn->GetActorLocation();
	const FRotator ReviveRotation(0.f, RescuerPawn->GetActorRotation().Yaw, 0.f);
	int32 RevivedCount = 0;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Teammate = It->Get();
		ASOMatchPlayerState* Player = IsValid(Teammate) ? Teammate->GetPlayerState<ASOMatchPlayerState>() : nullptr;
		if (Teammate == Requester || !IsValid(Player) || !Player->IsDead()
			|| Player->IsOnlyASpectator() || Player->IsInactive() || !State->PlayerArray.Contains(Player))
		{
			continue;
		}

		APawn* Pawn = Teammate->GetPawn();
		if (IsValid(Pawn))
		{
			// 기존 폰/인벤토리는 유지하고, 캡슐이 겹치면 엔진이 바로 옆 빈 위치로 보정한다.
			if (!Pawn->TeleportTo(ReviveLocation, ReviveRotation))
			{
				UE_LOG(LogSOMatch, Log, TEXT("DEBUG_REVIVE No room near %s for %s"), *Rescuer->GetPlayerName(), *Player->GetPlayerName());
				continue;
			}
		}
		else
		{
			// 맵 밖 추락 등으로 폰까지 제거된 경우에도 같은 위치에서 다시 생성한다.
			Pawn = SpawnDefaultPawnAtTransform(Teammate, FTransform(ReviveRotation, ReviveLocation));
			if (!IsValid(Pawn))
			{
				continue;
			}
			Teammate->Possess(Pawn);
		}

		Player->SetDead(false);
		Pawn->Restart();
		if (ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
			Movement->ClearAccumulatedForces();
			Movement->ForceClientAdjustment();
		}
		// 소유 클라이언트의 멈춘 이동과 예측 데이터도 초기화한다.
		Teammate->ClientSetLocation(Pawn->GetActorLocation(), ReviveRotation);
		Teammate->ClientRestart(Pawn);
		Pawn->ForceNetUpdate();
		++RevivedCount;
		UE_LOG(LogSOMatch, Log, TEXT("DEBUG_REVIVE Player=%s Rescuer=%s Match=%d Location=%s"),
			*Player->GetPlayerName(), *Rescuer->GetPlayerName(), MatchId, *Pawn->GetActorLocation().ToString());
	}
	return RevivedCount;
#else
	return 0;
#endif
}

void ASOGameMode::FailMatch(int32 MatchId)
{
	SetMatchState(SOMatchState::FailResult);
	UE_LOG(LogSOMatch, Log, TEXT("Match %d failed"), MatchId);
	OnMatchFailed.Broadcast(MatchId);
}

void ASOGameMode::StopPawn(APawn* Pawn) const
{
	if (const ACharacter* Character = Cast<ACharacter>(Pawn))
	{
		Character->GetCharacterMovement()->StopMovementImmediately();
		Character->GetCharacterMovement()->DisableMovement();
	}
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

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		StopPawn(It->Get() ? It->Get()->GetPawn() : nullptr);
	}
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
	DestroyResources();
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
	ResourceSpawner->SpawnResources(MatchId);
	OnResourcesSpawned.Broadcast(ResourceSpawner->GetResources(), MatchId);
	if (bRequireClientReadiness)
	{
		InvalidateClientReadiness();
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get(); PC && !PC->GetPawn() && !MustSpectate(PC))
			{
				RestartPlayer(PC);
			}
		}
	}

	UE_LOG(LogSOMatch, Log, TEXT("Match %d waiting"), MatchId);
}

void ASOGameMode::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();
	if (bRequireClientReadiness)
	{
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			if (ACharacter* Character = Cast<ACharacter>(It->Get() ? It->Get()->GetPawn() : nullptr))
			{
				Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			}
		}
	}

	const int32 MatchId = GetMatchId();

	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		if (!PlayerState || PlayerState->IsOnlyASpectator())
		{
			continue;
		}

		GiveStartingItems(PlayerState, MatchId);
	}

	UE_LOG(LogSOMatch, Log, TEXT("Match %d started"), MatchId);
	OnMatchStarted.Broadcast(MatchId);
}

void ASOGameMode::GiveStartingItems(APlayerState* PlayerState, int32 MatchId)
{
	if (!PlayerState)
	{
		return;
	}

	const FSOLevelBalanceRow* BalanceRow = GetBalance();
	const int32 BondCount = BalanceRow ? BalanceRow->StartingBondCount : 1;
	UE_LOG(LogSOMatch, Log, TEXT("%s gets %d bonds"), *PlayerState->GetPlayerName(), BondCount);

	// 받는 쪽이 있으면 지급은 그쪽에서
	if (OnStartingItemsGiven.IsBound())
	{
		OnStartingItemsGiven.Broadcast(PlayerState, BondCount, MatchId);
		return;
	}

	const APawn* Pawn = PlayerState->GetPawn();
	USOInventoryComponent* Inventory = Pawn ? Pawn->FindComponentByClass<USOInventoryComponent>() : nullptr;
	if (!Inventory)
	{
		UE_LOG(LogSOMatch, Warning, TEXT("%s has no inventory"), *PlayerState->GetPlayerName());
		return;
	}

	int32 LeftCount = BondCount;
	for (int32 Index = 0; Index < Inventory->GetInventorySlots().Num() && LeftCount > 0; ++Index)
	{
		LeftCount = Inventory->AddItemToSlot(Index, TEXT("Bond"), LeftCount, 0);
	}

	if (LeftCount > 0)
	{
		UE_LOG(LogSOMatch, Warning, TEXT("%s: %d bonds not given"), *PlayerState->GetPlayerName(), LeftCount);
	}
}

void ASOGameMode::DestroyResources()
{
	TArray<AActor*> Resources;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		// 맵에 놓인 건 남김
		if (!It->IsNetStartupActor() && (It->IsA<ASOMaterial>() || It->IsA<ASOPickupItem>() || It->IsA<ASOBackpack>()))
		{
			Resources.Add(*It);
		}
	}

	for (AActor* Resource : Resources)
	{
		Resource->Destroy();
	}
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
