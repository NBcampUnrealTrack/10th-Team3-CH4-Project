#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "Net/UnrealNetwork.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOMatchStateReplicationTest,
	"StickOn.Network.MatchStateReplication", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOMatchStateReplicationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	ASOGameState* State = World->SpawnActor<ASOGameState>();
	ASOMatchPlayerState* Player = World->SpawnActor<ASOMatchPlayerState>();
	if (!TestNotNull(TEXT("GameState"), State) || !TestNotNull(TEXT("PlayerState"), Player))
	{
		World->DestroyWorld(false);
		return false;
	}

	// Prevent regression to server-only fields or owner-only match records.
	auto CheckReplication = [this](AActor* Actor, const TCHAR* Name)
	{
		// No NetDriver exists in this unit test, so initialize its class replication indices explicitly.
		Actor->GetClass()->SetUpRuntimeReplicationData();
		FProperty* Property = FindFProperty<FProperty>(Actor->GetClass(), Name);
		if (!TestNotNull(Name, Property))
		{
			return;
		}
		TestTrue(FString(Name) + TEXT(" replicated with notification"), Property->HasAllPropertyFlags(CPF_Net | CPF_RepNotify));
		TArray<FLifetimeProperty> Properties;
		Actor->GetLifetimeReplicatedProps(Properties);
		const FLifetimeProperty* Entry = Properties.FindByPredicate([Property](const FLifetimeProperty& Candidate)
		{
			return Candidate.RepIndex == Property->RepIndex;
		});
		TestTrue(FString(Name) + TEXT(" registered for all peers"), Entry && Entry->Condition == COND_None);
	};
	for (const TCHAR* Name : { TEXT("MatchId"), TEXT("MatchStartTime"), TEXT("MatchEndTime"), TEXT("ClearTime") })
	{
		CheckReplication(State, Name);
	}
	CheckReplication(Player, TEXT("bIsDead"));
	CheckReplication(Player, TEXT("RescueCount"));

	State->SetMatchId(7);
	State->SetMatchEndTime(50);
	State->SetMatchStartTime(10);
	State->SetMatchEndTime(35);
	State->SetMatchEndTime(90);
	State->SetClearTime(25);
	TestEqual(TEXT("End time is recorded once after start"), State->GetMatchTime(), 25.f);
	Player->SetDead(true);
	Player->AddRescue();
	Player->AddRescue();

	// Simulate a non-authority actor calling the public mutation API.
	State->SetRole(ROLE_SimulatedProxy);
	Player->SetRole(ROLE_SimulatedProxy);
	State->SetMatchId(99);
	State->SetMatchStartTime(100);
	State->SetMatchEndTime(200);
	State->SetClearTime(999);
	State->ResetTimes();
	Player->SetDead(false);
	Player->AddRescue();
	Player->Reset();
	TestEqual(TEXT("Client cannot change match ID"), State->GetMatchId(), 7);
	TestEqual(TEXT("Client cannot change start time"), State->GetMatchStartTime(), 10.0);
	TestEqual(TEXT("Client cannot reset match time"), State->GetMatchTime(), 25.f);
	TestEqual(TEXT("Client cannot change clear time"), State->GetClearTime(), 25.f);
	TestTrue(TEXT("Client cannot clear death state"), Player->IsDead());
	TestEqual(TEXT("Client cannot change rescue count"), Player->GetRescueCount(), 2);

	State->SetRole(ROLE_Authority);
	Player->SetRole(ROLE_Authority);
	State->Reset();
	Player->Reset();
	TestEqual(TEXT("Reset preserves the existing match ID rule"), State->GetMatchId(), 7);
	TestEqual(TEXT("Reset clears time"), State->GetMatchTime(), 0.f);
	TestEqual(TEXT("Reset clears result"), State->GetClearTime(), -1.f);
	TestFalse(TEXT("Reset revives player"), Player->IsDead());
	TestEqual(TEXT("Reset clears rescues"), Player->GetRescueCount(), 0);
	World->DestroyWorld(false);
	return true;
}

#endif
