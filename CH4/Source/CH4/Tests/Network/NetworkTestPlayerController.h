#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "Player/Controller/SOPlayerController.h"
#include "NetworkTestPlayerController.generated.h"

class ANetworkTestTarget;
class UNetworkTestPauseMenu;
class UNetworkTestVoiceTalker;

// Observes replicated fixture data and acknowledges it through the owned RPC.
UCLASS(NotBlueprintable)
class CH4_API ANetworkTestPlayerController : public ASOPlayerController
{
	GENERATED_BODY()

public:
	void ToggleGameMenu();
	bool IsGameMenuOpen() const;
	void SetVoiceSensitivity(float Value);
	void SetRemoteVoiceVolume(float Value);
	float VoiceSensitivity = 0.5f;
	float RemoteVoiceVolume = 1.0f;
	FString DescribeConnection() const;
	FString DescribeReadiness() const;
	UFUNCTION(Exec)
	void NetworkTestActivate();
	UFUNCTION(Exec)
	void NetworkTestLeaveSession();
	UFUNCTION(Exec)
	void NetworkTestStartVoice();
	UFUNCTION(Exec)
	void NetworkTestStopVoice();
	UFUNCTION(Exec)
	void NetworkTestToggleVoiceMode();
	bool IsVoiceActivationEnabled() const { return bVoiceActivationEnabled; }
	const FString& GetLastTestAction() const
	{
		return LastTestAction;
	}

protected:
	virtual void ClientRestart_Implementation(APawn* NewPawn) override;
	virtual void SetupInputComponent() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY()
	TArray<TObjectPtr<UNetworkTestVoiceTalker>> VoiceTalkers;
	UPROPERTY()
	TObjectPtr<UNetworkTestPauseMenu> GameMenu;
	void RefreshPlayerMovementGate();
	TWeakObjectPtr<APawn> GatedPawn;
	bool bPlayerMovementUnlocked = false;
	bool bVoiceActivationEnabled = false;
	void ReleaseVoiceKey();
	void ReportConnection();
	void CheckInitialData();
	void CheckMatchInitialData();
	bool IsPlayerMovementAllowed() const;
	int32 ObservedMatchId = INDEX_NONE;
	FString LastMatchSnapshot;
	UFUNCTION(Server, Reliable)
	void ServerConfirmMatchReady(int32 MatchId, int32 Generation, APawn* ObservedPawn);
	void RunAuthorityProbe();
	ANetworkTestTarget* FindTestTarget(int32 TargetIndex) const;

	UFUNCTION(Server, Reliable)
	void ServerTryActivateTestTarget(FGuid RoundId, int32 Generation, APawn* ClaimedPawn,
		AActor* TargetActor, int32 RequestIndex);

	UFUNCTION(Client, Reliable)
	void ClientTestActivationResult(int32 RequestIndex, FName Result);

	UFUNCTION(Server, Reliable)
	void ServerConfirmInitialData(FGuid RoundId, int32 Generation, APawn* ObservedPawn);

	FTimerHandle ReportTimer;
	FString LastSnapshot;
	bool bAppliedTestName = false;
	FGuid ObservedRoundId;
	int32 ObservedGeneration = INDEX_NONE;
	TWeakObjectPtr<APawn> InitialPawn;
	double ObservedAt = 0.0;
	bool bSentInitialData = false;
	bool bRequestedTestDisconnect = false;
	bool bSentEarlyAction = false;
	bool bObservedRetiringTarget = false;
	bool bSentAuthorityProbe = false;
	TWeakObjectPtr<ANetworkTestTarget> RetiringTarget;
	FString LastTestAction = TEXT("MOCK action: console command NetworkTestActivate");
};

UCLASS(NotBlueprintable)
class CH4_API ANetworkTestHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
