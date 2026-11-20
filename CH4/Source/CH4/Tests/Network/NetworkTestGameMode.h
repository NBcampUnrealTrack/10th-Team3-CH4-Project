#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "NetworkTestGameMode.generated.h"

class ANetworkTestTarget;

DECLARE_LOG_CATEGORY_EXTERN(LogNetworkTest, Log, All);

// Connection/readiness fixture. Blueprint variants can select a character test setup.
UCLASS(Blueprintable)
class CH4_API ANetworkTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ANetworkTestGameMode();
	virtual void InitGameState() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	FName TryActivateTestTarget(APlayerController* Requester, FGuid RoundId, int32 Generation,
		APawn* ClaimedPawn, AActor* TargetActor, int32 RequestIndex);
	void ConfirmInitialData(APlayerController* Requester, const FGuid& RoundId,
		int32 Generation, APawn* ObservedPawn);
	virtual void PreLogin(const FString& Options, const FString& Address,
		const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole,
		const FString& Portal, const FString& Options,
		const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void RestartPlayer(AController* NewPlayer) override;

protected:
	UPROPERTY(EditDefaultsOnly, Category = "Network Test")
	bool bSpawnTestTargets = true;

private:
	static constexpr int32 Capacity = 2;
	int32 CountControllers() const;
	FString CheckAdmission(const FString& Options) const;
	void InvalidateReadiness();
	bool IsParticipantReady(APlayerController* Participant, APawn* ExpectedPawn) const;
	TSet<TWeakObjectPtr<APlayerController>> Participants;
	TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<APawn>> ReadyPlayers;
	void RetireTestTarget();
	FTimerHandle RetireTargetTimer;
	UPROPERTY()
	TArray<TObjectPtr<ANetworkTestTarget>> TestTargets;
};
