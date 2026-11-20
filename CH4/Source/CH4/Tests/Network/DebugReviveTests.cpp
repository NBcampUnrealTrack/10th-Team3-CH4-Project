#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/SOGameMode.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSODebugReviveTest, "StickOn.Network.DebugRevive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSODebugReviveTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ASOGameMode* Mode = World->SpawnActor<ASOGameMode>();
	ASOGameState* State = World->SpawnActor<ASOGameState>();
	if (!TestNotNull(TEXT("GameMode"), Mode) || !TestNotNull(TEXT("GameState"), State))
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		return false;
	}
	Mode->GameState = State;
	Mode->DefaultPawnClass = ACharacter::StaticClass();
	State->SetMatchId(7);
	// Set up an ongoing match without starting a map's resource/cinematic lifecycle.
	FNameProperty* Phase = FindFProperty<FNameProperty>(AGameMode::StaticClass(), TEXT("MatchState"));
	if (!TestNotNull(TEXT("Match phase property"), Phase))
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		return false;
	}
	Phase->SetPropertyValue_InContainer(Mode, MatchState::InProgress);

	auto AddPlayer = [World, State](const FVector& Location)
	{
		APlayerController* PC = World->SpawnActor<APlayerController>();
		// This isolated world does not run actor PostInitializeComponents.
		World->AddController(PC);
		ASOMatchPlayerState* PS = World->SpawnActor<ASOMatchPlayerState>();
		PS->SetOwner(PC);
		PC->PlayerState = PS;
		State->AddPlayerState(PS);
		PC->Possess(World->SpawnActor<ACharacter>(Location, FRotator::ZeroRotator));
		return PC;
	};
	APlayerController* Rescuer = AddPlayer(FVector(1000, 2000, 1000));
	APlayerController* Teammate = AddPlayer(FVector(0, 0, -1000));
	ACharacter* OriginalPawn = CastChecked<ACharacter>(Teammate->GetPawn());
	ASOMatchPlayerState* RescuerState = Rescuer->GetPlayerState<ASOMatchPlayerState>();
	ASOMatchPlayerState* TeammateState = Teammate->GetPlayerState<ASOMatchPlayerState>();
	TeammateState->AddRescue();
	TestTrue(TEXT("Boundary elimination succeeds"), Mode->KillPlayer(TeammateState, 7));
	TestTrue(TEXT("Elimination stops movement"), OriginalPawn->GetCharacterMovement()->MovementMode == MOVE_None);
	const FVector DeadLocation = OriginalPawn->GetActorLocation();
	const FVector RescuerLocation = Rescuer->GetPawn()->GetActorLocation();
	TestEqual(TEXT("Both controllers are registered"), World->GetNumPlayerControllers(), 2);
	TestTrue(TEXT("Rescuer owns its pawn"), Rescuer->GetPawn()->GetController() == Rescuer);
	TestTrue(TEXT("Rescuer pawn has matching player state"), Rescuer->GetPawn()->GetPlayerState() == RescuerState);

	TestEqual(TEXT("Stale match request rejected"), Mode->DebugReviveTeammates(Rescuer, 6), 0);
	TestEqual(TEXT("Dead requester rejected"), Mode->DebugReviveTeammates(Teammate, 7), 0);
	TestTrue(TEXT("Rejected requests keep death state"), TeammateState->IsDead());
	TestTrue(TEXT("Rejected requests keep location"), OriginalPawn->GetActorLocation().Equals(DeadLocation));
	Mode->SetRole(ROLE_SimulatedProxy);
	TestEqual(TEXT("Non-authority cannot revive"), Mode->DebugReviveTeammates(Rescuer, 7), 0);
	Mode->SetRole(ROLE_Authority);

	TestEqual(TEXT("Alive teammate revives one eliminated player"), Mode->DebugReviveTeammates(Rescuer, 7), 1);
	TestFalse(TEXT("Death flag is cleared"), TeammateState->IsDead());
	TestTrue(TEXT("Existing pawn and its inventory are preserved"), Teammate->GetPawn() == OriginalPawn);
	TestTrue(TEXT("Revived pawn is near rescuer with collision adjustment"),
		FVector::Dist(OriginalPawn->GetActorLocation(), RescuerLocation) < 250.f);
	TestTrue(TEXT("Revived movement is enabled"), OriginalPawn->GetCharacterMovement()->MovementMode != MOVE_None);
	TestTrue(TEXT("Revived velocity is cleared"), OriginalPawn->GetVelocity().IsNearlyZero());
	TestEqual(TEXT("Both players are alive"), State->GetAlivePlayerCount(), 2);
	TestEqual(TEXT("Debug revive preserves rescue score"), TeammateState->GetRescueCount(), 1);
	TestEqual(TEXT("Debug revive does not award rescuer score"), RescuerState->GetRescueCount(), 0);
	TestEqual(TEXT("Repeated Z does nothing to living players"), Mode->DebugReviveTeammates(Rescuer, 7), 0);
	TestTrue(TEXT("Rescuer is not moved"), Rescuer->GetPawn()->GetActorLocation().Equals(RescuerLocation));

	// A removed pawn must be recreated, while spectators/disconnected players stay excluded.
	TeammateState->SetDead(true);
	Teammate->UnPossess();
	OriginalPawn->Destroy();
	TeammateState->SetIsOnlyASpectator(true);
	TestEqual(TEXT("Spectator cannot be revived"), Mode->DebugReviveTeammates(Rescuer, 7), 0);
	TeammateState->SetIsOnlyASpectator(false);
	TeammateState->SetIsInactive(true);
	TestEqual(TEXT("Inactive player cannot be revived"), Mode->DebugReviveTeammates(Rescuer, 7), 0);
	TeammateState->SetIsInactive(false);
	TestEqual(TEXT("Missing pawn is recreated"), Mode->DebugReviveTeammates(Rescuer, 7), 1);
	TestNotNull(TEXT("Recreated pawn is possessed"), Teammate->GetPawn().Get());
	TestFalse(TEXT("Recreated player is alive"), TeammateState->IsDead());

	TeammateState->SetDead(true);
	Phase->SetPropertyValue_InContainer(Mode, SOMatchState::FailResult);
	TestEqual(TEXT("Finished match cannot be revived"), Mode->DebugReviveTeammates(Rescuer, 7), 0);
	TestTrue(TEXT("Finished match preserves death state"), TeammateState->IsDead());
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

#endif
