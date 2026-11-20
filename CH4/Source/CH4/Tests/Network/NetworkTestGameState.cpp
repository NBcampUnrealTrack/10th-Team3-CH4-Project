#include "NetworkTestGameState.h"

#include "Net/UnrealNetwork.h"
#include "NetworkTestGameMode.h"

void ANetworkTestGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ANetworkTestGameState, Readiness);
}

void ANetworkTestGameState::OnRep_Readiness()
{
	UE_LOG(LogNetworkTest, Display,
		TEXT("NET_TEST Readiness Round=%s Generation=%d Players=%d Ready=%d Started=%d Starts=%d Time=%.3f Mock=1"),
		*Readiness.RoundId.ToString(), Readiness.Generation, Readiness.PlayerCount,
		Readiness.ReadyCount, Readiness.bStarted ? 1 : 0, Readiness.StartCount, Readiness.ServerStartTime);
}

void ANetworkTestGameState::PublishReadiness()
{
	check(HasAuthority());
	OnRep_Readiness(); // Listen host observes the same snapshot as remote peers.
	ForceNetUpdate();
}
