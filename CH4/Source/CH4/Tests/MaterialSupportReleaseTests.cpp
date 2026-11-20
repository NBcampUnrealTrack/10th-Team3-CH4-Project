#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "SOMaterial/SOMaterial.h"
#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOMaterialSupportReleaseTest,
	"StickOn.Material.SupportReleaseRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOMaterialSupportReleaseTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ACharacter* Supporter = World->SpawnActor<ACharacter>(FVector(0, 0, 1000), FRotator::ZeroRotator);
	ASOMaterial* Board = World->SpawnActor<ASOMaterial>(FVector(300, 0, 1000), FRotator::ZeroRotator);
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Project/Tests/Network/SM_NetworkPlank.SM_NetworkPlank"));
	if (!TestNotNull(TEXT("Supporter"), Supporter) || !TestNotNull(TEXT("Board"), Board) || !TestNotNull(TEXT("Mesh"), Mesh))
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		return false;
	}
#if WITH_EDITOR
	// Asset compilation can defer physics creation when the mesh is first loaded by a test.
	TArray<UStaticMesh*> FixtureMeshes{Mesh};
	FStaticMeshCompilingManager::Get().FinishCompilation(FixtureMeshes);
#endif
	USceneComponent* Hand = NewObject<USceneComponent>(Supporter);
	Hand->ComponentTags.Add(TEXT("GrabPoint"));
	Hand->SetupAttachment(Supporter->GetRootComponent());
	Hand->RegisterComponent();
	UStaticMeshComponent* Body = CastChecked<UStaticMeshComponent>(Board->GetRootComponent());
	Body->SetStaticMesh(Mesh);
	Body->RecreatePhysicsState();

	// Supported physics-drag boards can retain a small floor penetration from contact.
	AActor* FloorActor = World->SpawnActor<AActor>();
	UBoxComponent* Floor = NewObject<UBoxComponent>(FloorActor);
	FloorActor->SetRootComponent(Floor);
	Floor->SetBoxExtent(FVector(500, 500, 50));
	Floor->SetCollisionProfileName(TEXT("BlockAll"));
	Floor->RegisterComponent();
	FloorActor->SetActorLocation(FVector(300, 0, 900.5));

	Board->SetState(EMaterialState::Carried, Supporter);
	TestTrue(TEXT("Carry setup succeeds"), Board->GetState() == EMaterialState::Carried);
	TestTrue(TEXT("Carry physics is active in the game world"), Body->IsSimulatingPhysics());
	TestTrue(TEXT("A board contacting the floor can be supported"), Board->BeginSupport(Supporter));
	TestTrue(TEXT("Support blocks the player"), Body->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block);

	// The gust moves the supporter, while Supported disables the board's physics.
	Supporter->SetActorLocation(FVector(150, 0, 1000));
	float ReachRatio = 0.f;
	TestTrue(TEXT("Gust displacement exceeds the support reach limit"),
		Board->TryGetSupporReachRatio(Supporter, 100.f, ReachRatio) && ReachRatio > 1.f);
	TestTrue(TEXT("Forced support release is accepted"), Board->EndSupport(Supporter));
	const EMaterialState AfterRelease = Board->GetState();
	const FVector StuckLocation = Board->GetActorLocation();
	AddInfo(FString::Printf(TEXT("After forced release: State=%s Physics=%d Pawn=%d Visibility=%d ReachRatio=%.2f"),
		*StaticEnum<EMaterialState>()->GetNameStringByValue(static_cast<int64>(AfterRelease)),
		Body->IsSimulatingPhysics(), static_cast<int32>(Body->GetCollisionResponseToChannel(ECC_Pawn)),
		static_cast<int32>(Body->GetCollisionResponseToChannel(ECC_Visibility)), ReachRatio));
	for (int32 Attempt = 0; Attempt < 3; ++Attempt)
	{
		Board->SetState(EMaterialState::Free, nullptr);
	}
	AddInfo(FString::Printf(TEXT("After three recovery attempts: State=%s Unmoved=%d"),
		*StaticEnum<EMaterialState>()->GetNameStringByValue(static_cast<int64>(Board->GetState())),
		Board->GetActorLocation().Equals(StuckLocation)));
	TestTrue(TEXT("A released board must recover instead of remaining non-colliding and ungrabbable"),
		Board->GetState() == EMaterialState::Free && Body->IsSimulatingPhysics()
		&& Body->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block);
	TestTrue(TEXT("Floor contact recovers immediately above the same surface"),
		AfterRelease == EMaterialState::Free && Board->GetActorLocation().Z > 1000.5
		&& Board->GetActorLocation().Z < 1003.0);
	FHitResult GrabHit;
	TestTrue(TEXT("Recovered board is visible to interaction traces"),
		World->LineTraceSingleByChannel(GrabHit, Board->GetActorLocation() + FVector(0, 0, 100),
			Board->GetActorLocation() - FVector(0, 0, 100), ECC_Visibility)
		&& GrabHit.GetActor() == Board);
	TestTrue(TEXT("Recovered board can be grabbed again"), Board->TryBeginCarryAt(Supporter, FVector(-50, 0, 0)));
	TestTrue(TEXT("Recovered board can be released again"), Board->TryRelease(Supporter, false));

	FloorActor->Destroy();
	auto SpawnBlocker = [World](const FVector& Location, const FVector& Extent)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		Box->RegisterComponent();
		Actor->SetActorLocation(Location);
		return Actor;
	};
	auto BeginSupportAtOrigin = [this, Board, Supporter](const FVector& Scale)
	{
		Supporter->SetActorLocation(FVector(0, 0, 1000));
		Board->SetActorScale3D(Scale);
		Board->SetActorLocation(FVector(300, 0, 1000), false, nullptr, ETeleportType::TeleportPhysics);
		Board->SetState(EMaterialState::Carried, Supporter);
		TestTrue(TEXT("Support setup succeeds"), Board->BeginSupport(Supporter));
	};
	auto CheckRecovered = [this, Board, Body](const TCHAR* Context)
	{
		TestTrue(Context, Board->GetState() == EMaterialState::Free && Body->IsSimulatingPhysics()
			&& Body->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block);
	};

	// A thin wall must push the board back to its original side, not through the wall.
	AActor* Wall = SpawnBlocker(FVector(305, 0, 1000), FVector(0.5, 500, 500));
	BeginSupportAtOrigin(FVector(0.1, 1, 1));
	Board->EndSupport(Supporter);
	CheckRecovered(TEXT("Wall contact recovers collision and physics"));
	TestTrue(TEXT("Wall recovery stays on the original side"),
		Board->GetActorLocation().X < 299.5 && Board->GetActorLocation().X > 297.0);
	Wall->Destroy();

	// Both contact normals are needed when the board touches a floor/wall corner.
	FloorActor = SpawnBlocker(FVector(300, 0, 900.5), FVector(500, 500, 50));
	Wall = SpawnBlocker(FVector(399.5, 0, 1000), FVector(50, 500, 500));
	BeginSupportAtOrigin(FVector::OneVector);
	Board->EndSupport(Supporter);
	CheckRecovered(TEXT("Corner contact recovers collision and physics"));
	TestTrue(TEXT("Corner recovery clears both surfaces"),
		Board->GetActorLocation().X < 299.5 && Board->GetActorLocation().Z > 1000.5);
	Wall->Destroy();

	// No valid pose exists in this gap. A recovery must not tunnel through its ceiling.
	AActor* Ceiling = SpawnBlocker(FVector(300, 0, 1100.25), FVector(500, 500, 50));
	BeginSupportAtOrigin(FVector::OneVector);
	Board->EndSupport(Supporter);
	TestTrue(TEXT("Blocked recovery waits without teleporting through another surface"),
		Board->GetState() == EMaterialState::PendingRelease
		&& Board->GetActorLocation().Equals(FVector(300, 0, 1000)));
	Ceiling->Destroy();
	// Exercise the actual pending-release Tick retry once space becomes available.
	static_cast<AActor*>(Board)->Tick(0.1f);
	CheckRecovered(TEXT("Pending release recovers automatically when space becomes available"));
	FloorActor->Destroy();
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

#endif
