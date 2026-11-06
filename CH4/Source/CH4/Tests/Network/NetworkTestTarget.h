#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NetworkTestTarget.generated.h"

USTRUCT()
struct FNetworkTestActivationSnapshot
{
	GENERATED_BODY()

	UPROPERTY()
	int32 TargetIndex = INDEX_NONE;

	UPROPERTY()
	int32 ActivationCount = 0;

	UPROPERTY()
	int32 ActivatorId = INDEX_NONE;
};

// Unowned shared fixture. All requests enter through the owning controller.
UCLASS(NotBlueprintable)
class CH4_API ANetworkTestTarget : public AActor
{
	GENERATED_BODY()

public:
	ANetworkTestTarget();
	const FNetworkTestActivationSnapshot& GetActivation() const
	{
		return Activation;
	}
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	friend class ANetworkTestGameMode;

	UPROPERTY(ReplicatedUsing = OnRep_Activation)
	FNetworkTestActivationSnapshot Activation;

	UFUNCTION()
	void OnRep_Activation();

	void PublishActivation();
};
