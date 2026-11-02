#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "NetworkTestPlayerController.generated.h"

// Observes replicated fixture data and acknowledges it through the owned RPC.
UCLASS(NotBlueprintable)
class CH4_API ANetworkTestPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	FString DescribeConnection() const;
	FString DescribeReadiness() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void ReportConnection();
	void CheckInitialData();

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
};

UCLASS(NotBlueprintable)
class CH4_API ANetworkTestHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
