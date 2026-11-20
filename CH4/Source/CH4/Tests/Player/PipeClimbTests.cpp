#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "Player/Component/SOCharacterMovementComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOPipeClimbPositionTest,
	"StickOn.Player.PipeClimb.KeepsGrabPosition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOPipeClimbPositionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());

	AActor* Pipe = World->SpawnActor<AActor>();
	UBoxComponent* PipeCollision = NewObject<UBoxComponent>(Pipe);
	Pipe->SetRootComponent(PipeCollision);
	Pipe->AddInstanceComponent(PipeCollision);
	PipeCollision->SetBoxExtent(FVector(10.f, 60.f, 400.f));
	PipeCollision->SetCollisionProfileName(TEXT("BlockAll"));
	PipeCollision->RegisterComponent();
	Pipe->SetActorLocation(FVector(80.f, 0.f, 200.f));
	Pipe->Tags.Add(TEXT("Pipe"));

	ACameraActor* Camera = World->SpawnActor<ACameraActor>();
	APlayerController* Controller = World->SpawnActor<APlayerController>();
	Controller->bAutoManageActiveCameraTarget = false;
	if (!TestNotNull(TEXT("Test camera manager"), Controller->PlayerCameraManager.Get()))
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return false;
	}

	// Different capsule sizes also cover grabs already within the old 30 cm threshold.
	for (const float Radius : { 18.f, 42.f, 60.f })
	{
		const FVector Start(Radius < 30.f ? 45.f : 0.f, 0.f, 200.f);
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASOPlayerCharacter* Character = World->SpawnActor<ASOPlayerCharacter>(Start, FRotator(0.f, 35.f, 0.f), SpawnParams);
		Character->GetCapsuleComponent()->SetCapsuleSize(Radius, 96.f);
		// This fixture has no head skeleton; avoid querying a missing head socket each movement frame.
		Character->FindComponentByClass<UCameraComponent>()->AttachToComponent(
			Character->GetCapsuleComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		USkeletalMeshComponent* Mesh = Character->GetMesh();
		const FVector OriginalMeshOffset(-8.f, 3.f, -90.f);
		Mesh->SetRelativeLocation(OriginalMeshOffset);
		Character->CacheInitialMeshOffset(OriginalMeshOffset, Mesh->GetRelativeRotation());
		Character->DispatchBeginPlay();
		Controller->Possess(Character);
		Camera->SetActorLocationAndRotation(Start, FRotator::ZeroRotator);
		Controller->SetViewTarget(Camera);
		Controller->PlayerCameraManager->UpdateCamera(0.f);

		USOHoldingPipeComponent* Holding = Character->GetHoldingPipeComponent();
		USOCharacterMovementComponent* Movement = CastChecked<USOCharacterMovementComponent>(Character->GetCharacterMovement());
		TestTrue(TEXT("Grab succeeds"), Holding->TryGrab());
		TestTrue(TEXT("Grab enters flying movement"), Movement->IsFlying());
		TestTrue(TEXT("Grab faces the pipe without pitching the capsule"),
			Character->GetActorRotation().Equals(FRotator::ZeroRotator, 0.01f));

		const FVector GrabLocation = Character->GetActorLocation();
		TestEqual(TEXT("Grab preserves height"), GrabLocation.Z, Start.Z);
		TestTrue(TEXT("Capsule starts outside the blocking pipe"), GrabLocation.X + Radius < 70.f);
		const FVector GripMeshOffset = Mesh->GetRelativeLocation();
		TestTrue(TEXT("Visual grab compensates for the capsule clearance"),
			FMath::IsNearlyEqual(GripMeshOffset.X - OriginalMeshOffset.X, Radius + 2.0, 0.01));
		TestTrue(TEXT("Network smoothing uses the corrected visual position"),
			Character->GetBaseTranslationOffset().Equals(GripMeshOffset, 0.01f));
		Holding->GrabPipe(); // Replication can reapply the state after local prediction.
		TestTrue(TEXT("Reapplying grab does not accumulate mesh offsets"),
			Mesh->GetRelativeLocation().Equals(GripMeshOffset, 0.01f));

		// Run real CharacterMovement collision resolution, including the first movement frame.
		for (int32 Frame = 0; Frame < 60; ++Frame)
		{
			Movement->MoveAutonomous(Frame / 60.f, 1.f / 60.f, 0, FVector::UpVector * 2048.f);
		}
		const FVector ClimbedLocation = Character->GetActorLocation();
		TestTrue(TEXT("Climbing increases height"), ClimbedLocation.Z > GrabLocation.Z + 10.f);
		TestTrue(TEXT("Climbing keeps the original horizontal position"),
			FVector::Dist2D(ClimbedLocation, GrabLocation) < 0.1f);
		TestTrue(TEXT("Climbing keeps the corrected mesh position"),
			Mesh->GetRelativeLocation().Equals(GripMeshOffset, 0.01f));

		// Looking sideways while holding click must not snap to a fresh impact point.
		Camera->SetActorLocation(Start + FVector(0.f, 20.f, 0.f));
		Controller->PlayerCameraManager->UpdateCamera(0.f);
		const FVector ClimbVelocity = Movement->Velocity;
		TestTrue(TEXT("Repeated grab input remains attached"), Holding->TryGrab());
		TestTrue(TEXT("Repeated input keeps position"), Character->GetActorLocation().Equals(ClimbedLocation, 0.01f));
		TestTrue(TEXT("Repeated input keeps climbing velocity"), Movement->Velocity.Equals(ClimbVelocity, 0.01f));

		Holding->ExitPipe();
		TestFalse(TEXT("Release clears grab state"), Holding->GetbHasPipe());
		TestTrue(TEXT("Release restores falling"), Movement->IsFalling());
		TestTrue(TEXT("Release restores the original mesh position"),
			Mesh->GetRelativeLocation().Equals(OriginalMeshOffset, 0.01f));
		TestTrue(TEXT("Release restores the original network smoothing target"),
			Character->GetBaseTranslationOffset().Equals(OriginalMeshOffset, 0.01f));
		Controller->UnPossess();
		Character->Destroy();
	}

	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
