#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameFramework/GameMode.h"
#include "SOGameMode.generated.h"

class ASOGameState;
class USOResourceSpawnerComponent;
struct FSOLevelBalanceRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMatchSignature, int32, MatchId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FPlayerMatchSignature, APlayerState*, PlayerState, int32, MatchId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FStartingItemSignature, APlayerState*, PlayerState, int32, BondCount, int32, MatchId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FResourceSpawnSignature, const TArray<AActor*>&, Resources, int32, MatchId);

// 기본 시작은 외부 StartMatch 호출. AutoStartMatch URL 옵션은 필요 인원 입장 후 자동 시작.
UCLASS()
class CH4_API ASOGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	ASOGameMode();

	virtual void StartMatch() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
		const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	void ConfirmClientReady(APlayerController* Requester, int32 MatchId, int32 Generation, APawn* ObservedPawn);

	// 맵 밖 이탈 확정 시
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Match")
	bool KillPlayer(APlayerState* PlayerState, int32 MatchId);

	// 디버그 Z 입력. 서버가 요청자의 생존 여부와 위치를 확인한다. Shipping에서는 비활성.
	int32 DebugReviveTeammates(APlayerController* Requester, int32 MatchId);

	// 조명탄 상호작용에서 호출
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Match")
	bool TryClearMatch(APawn* Activator, int32 MatchId);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Match")
	bool EndCinematic(int32 MatchId);

	// 실패 결과 화면에서만 받음
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Match")
	bool RetryMatch(int32 MatchId);

	// 같은 RescueId는 한 번만 셈
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Match")
	bool AddRescue(APlayerState* Rescuer, int32 RescueId, int32 MatchId);

	UFUNCTION(BlueprintPure, Category = "Match")
	int32 GetMatchId() const;

	UPROPERTY(BlueprintAssignable, Category = "Match")
	FResourceSpawnSignature OnResourcesSpawned;

	UPROPERTY(BlueprintAssignable, Category = "Match")
	FMatchSignature OnMatchStarted;

	UPROPERTY(BlueprintAssignable, Category = "Match")
	FStartingItemSignature OnStartingItemsGiven;

	// 유령 전환, 소지품 드롭 등
	UPROPERTY(BlueprintAssignable, Category = "Match")
	FPlayerMatchSignature OnPlayerDied;

	UPROPERTY(BlueprintAssignable, Category = "Match")
	FPlayerMatchSignature OnMatchCleared;

	UPROPERTY(BlueprintAssignable, Category = "Match")
	FMatchSignature OnMatchFailed;

	// 재도전 시. 이전 판 자원·설치물·인벤토리 초기화용
	UPROPERTY(BlueprintAssignable, Category = "Match")
	FMatchSignature OnMatchReset;

protected:
	virtual bool ReadyToStartMatch_Implementation() override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	virtual bool PlayerCanRestart_Implementation(APlayerController* Player) override;
	UPROPERTY(EditDefaultsOnly, Category = "Match|Network")
	bool bRequireClientReadiness = false;
	virtual void OnMatchStateSet() override;
	virtual void HandleMatchIsWaitingToStart() override;
	virtual void HandleMatchHasStarted() override;
	virtual bool ShouldSpawnAtStartSpot(AController* Player) override;

	const FSOLevelBalanceRow* GetBalance() const;
	ASOGameState* GetSOGameState() const;
	bool IsCurrentMatch(int32 MatchId, const TCHAR* Context) const;

	UPROPERTY(EditDefaultsOnly, Category = "Match", meta = (RowType = "/Script/CH4.SOLevelBalanceRow"))
	FDataTableRowHandle Balance;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Resource")
	TObjectPtr<USOResourceSpawnerComponent> ResourceSpawner;

private:
	int32 GetRequiredPlayers() const;
	int32 CountParticipants(const AController* Excluded = nullptr) const;
	bool AreClientsReady() const;
	void InvalidateClientReadiness(const AController* Excluded = nullptr);
	FString CheckNetworkAdmission(const FString& Options) const;
	TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<APawn>> ReadyClients;
	TSet<int32> RescueIds;

	void GiveStartingItems(APlayerState* PlayerState, int32 MatchId);
	void FailMatch(int32 MatchId);
	void StopPawn(APawn* Pawn) const;
	// 플레이어가 떨어뜨리거나 설치한 것까지
	void DestroyResources();
};
