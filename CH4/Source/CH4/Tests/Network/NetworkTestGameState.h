#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "NetworkTestGameState.generated.h"

// Technical readiness fixture only; no inventory, user-ready or product phase.
USTRUCT()
struct FNetworkTestReadinessSnapshot
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid RoundId;

	UPROPERTY()
	int32 Generation = 0;

	UPROPERTY()
	int32 PlayerCount = 0;

	UPROPERTY()
	int32 ReadyCount = 0;

	UPROPERTY()
	bool bStarted = false;

	UPROPERTY()
	int32 StartCount = 0;

	UPROPERTY()
	double ServerStartTime = 0.0;
};

UCLASS(NotBlueprintable)
class CH4_API ANetworkTestGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	const FNetworkTestReadinessSnapshot& GetReadiness() const
	{
		return Readiness;
	}
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	friend class ANetworkTestGameMode;

	UPROPERTY(ReplicatedUsing = OnRep_Readiness)
	FNetworkTestReadinessSnapshot Readiness;

	UFUNCTION()
	void OnRep_Readiness();

	void PublishReadiness();
};
