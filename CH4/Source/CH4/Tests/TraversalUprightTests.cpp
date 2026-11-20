#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "TimerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOTraversalUprightTest, "StickOn.Player.TraversalUpright",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOTraversalUprightTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ASOPlayerCharacter* Character = World->SpawnActor<ASOPlayerCharacter>();
	APlayerController* Controller = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Character"), Character) || !TestNotNull(TEXT("Controller"), Controller))
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		return false;
	}
	// The native test character has no skeletal mesh or head socket.
	Character->FindComponentByClass<UCameraComponent>()->AttachToComponent(
		Character->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Controller->Possess(Character);
	USOParkourComponent* Parkour = Character->GetParkourComponent();
	USOHoldingPipeComponent* Pipe = Character->GetHoldingPipeComponent();
	Parkour->BeginPlay();
	Pipe->BeginPlay();
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();

	auto CheckUpright = [this, Character](const TCHAR* Context)
	{
		const FRotator Rotation = Character->GetActorRotation();
		TestTrue(FString(Context) + TEXT(": capsule is upright"),
			FMath::IsNearlyZero(Rotation.Pitch, 0.01) && FMath::IsNearlyZero(Rotation.Roll, 0.01));
		TestTrue(FString(Context) + TEXT(": forward is horizontal"),
			FMath::IsNearlyZero(Character->GetActorForwardVector().Z, 0.001));
	};
	auto SpawnBox = [World](const FVector& Location, const FVector& Extent, const FRotator& Rotation)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Box->RegisterComponent();
		Actor->SetActorLocationAndRotation(Location, Rotation);
		return Actor;
	};

	// Real box sweeps against a tilted ledge must not inherit its surface pitch.
	AActor* Ledge = SpawnBox(FVector(80, 0, 35), FVector(55, 100, 35), FRotator(20, 0, 0));
	Character->SetActorLocationAndRotation(FVector::ZeroVector, FRotator(-25, 0, 12));
	Movement->SetMovementMode(MOVE_Flying);
	Movement->Velocity = FVector(0, 0, -100);
	Parkour->GrabTrace();
	TestFalse(TEXT("A pending ledge trace cannot interrupt pipe climbing"), Parkour->GetbIsGrabbed());
	Movement->SetMovementMode(MOVE_Falling);
	Parkour->GrabTrace();
	TestTrue(TEXT("Falling character can grab a sloped ledge while recovering from tilt"), Parkour->GetbIsGrabbed());
	Parkour->UpdateGrabTransition();
	CheckUpright(TEXT("Sloped ledge transition"));
	Character->SetActorRotation(FRotator(-25, 0, 12));
	Parkour->DetachLedge();
	CheckUpright(TEXT("Interrupted ledge transition"));
	TestFalse(TEXT("Detach releases ledge state"), Parkour->GetbIsGrabbed());
	TestFalse(TEXT("Detach cancels transition timer"), World->GetTimerManager().IsTimerActive(Parkour->GrabTransitionTimerHandle));
	const FVector DetachedLocation = Character->GetActorLocation();
	Parkour->UpdateGrabTransition();
	TestTrue(TEXT("A late transition callback cannot move a detached character"), Character->GetActorLocation().Equals(DetachedLocation));
	Parkour->StopGrabTrace();
	Ledge->Destroy();

	// Near and far pipe hits take different position branches, but must both set a valid yaw.
	for (const double Distance : {25.0, 70.0})
	{
		Character->SetActorLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		Controller->SetControlRotation(FRotator::ZeroRotator);
		FVector ViewLocation;
		FRotator ViewRotation;
		Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
		const FRotator SurfaceRotation(20, ViewRotation.Yaw + 25, 0);
		AActor* PipeActor = SpawnBox(ViewLocation + ViewRotation.Vector() * Distance,
			FVector(5, 100, 100), SurfaceRotation);
		PipeActor->Tags.Add(TEXT("Pipe"));
		TestTrue(TEXT("Pipe surface can be grabbed"), Pipe->TryGrab());
		CheckUpright(Distance < 30 ? TEXT("Close pipe grab") : TEXT("Distant pipe grab"));
		TestTrue(TEXT("Both distance branches face the pipe surface"),
			FMath::IsNearlyEqual(Character->GetActorRotation().Yaw, SurfaceRotation.Yaw, 0.01));
		if (Distance < 30)
		{
			// 잡을 때 캡슐을 파이프 표면에서 반지름+여유만큼 떼어 두므로(PipeClimb.KeepsGrabPosition) 수평으로만 옮겨지고 높이는 그대로다
			TestTrue(TEXT("Close grab keeps height (moves only horizontally)"), FMath::IsNearlyZero(Character->GetActorLocation().Z, 0.01));
		}
		TestEqual(TEXT("Pipe grab enables climbing movement"), Movement->MovementMode, MOVE_Flying);
		Character->SetActorRotation(FRotator(-35, 25, 15));
		Pipe->ExitPipe();
		CheckUpright(TEXT("Pipe release"));
		TestFalse(TEXT("Pipe release clears grab state"), Pipe->GetbHasPipe());
		PipeActor->Destroy();
	}

	// Server RPC implementations and replication callbacks also enforce the invariant.
	Parkour->Server_Grab_Implementation(FVector::ZeroVector, FRotator(-30, 65, 20));
	CheckUpright(TEXT("Server ledge grab"));
	TestTrue(TEXT("Server preserves requested yaw"), FMath::IsNearlyEqual(Character->GetActorRotation().Yaw, 65.0, 0.01));
	Character->SetActorRotation(FRotator(-30, 65, 20));
	Parkour->Server_StopGrab_Implementation();
	CheckUpright(TEXT("Server ledge release"));
	Character->SetActorRotation(FRotator(-30, 65, 20));
	Parkour->OnRep_InGrabbed();
	CheckUpright(TEXT("Replicated ledge release"));
	TestTrue(TEXT("Replicated release restores controller yaw"), Character->bUseControllerRotationYaw);

	Pipe->Server_GrabPipe_Implementation(FVector::ZeroVector, FRotator(-30, 65, 20), nullptr);
	CheckUpright(TEXT("Server pipe grab"));
	Character->SetActorRotation(FRotator(-30, 65, 20));
	Pipe->Server_ExitPipe_Implementation();
	CheckUpright(TEXT("Server pipe release"));
	Character->SetActorRotation(FRotator(-30, 65, 20));
	Pipe->OnRep_GrabPipe();
	CheckUpright(TEXT("Replicated pipe release"));

	Character->SetActorRotation(FRotator(-30, 65, 20));
	static_cast<ACharacter*>(Character)->Landed(FHitResult());
	CheckUpright(TEXT("Landing recovery"));
	TestTrue(TEXT("Landing preserves yaw"), FMath::IsNearlyEqual(Character->GetActorRotation().Yaw, 65.0, 0.01));

	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

#endif
