#include "Tests/Network/WindPredictionTests.h"

#include "Components/BoxComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/SOLevelBalanceRow.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "Player/Component/SOCharacterMovementComponent.h"

ASOWindTestDirector::ASOWindTestDirector()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	Area->SetBoxExtent(FVector(20000.f));
}

void ASOWindTestDirector::BeginPlay()
{
	Super::BeginPlay();
	UDataTable* Table = NewObject<UDataTable>(this);
	Table->RowStruct = FSOLevelBalanceRow::StaticStruct();
	FSOLevelBalanceRow Row;
	Row.WindCharacterSpeed = 60.f;
	Row.GustInterval = 4.f;
	Row.GustDuration = 1.2f;
	Row.GustMultiplier = 5.f;
	FSOWindTier Tier;
	Tier.StartHeight = -1000.f;
	Tier.Scale = 1.f;
	Row.WindTiers.Add(Tier);
	Table->AddRow(TEXT("Test"), Row);
	Balance.DataTable = Table;
	Balance.RowName = TEXT("Test");
}

ASOWindTestCharacter::ASOWindTestCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	// The native fixture has no skeletal mesh or head socket.
	FindComponentByClass<UCameraComponent>()->SetupAttachment(GetRootComponent());
}

void ASOWindTestCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	if (!State || State->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		return;
	}
	const float Time = State->GetMatchTime();
	SetState(Time >= 8.f && Time < 9.3f ? ECurrentPlayerState::HoldingPipe : ECurrentPlayerState::Idle);
	if (IsLocallyControlled())
	{
		if (Time >= 6.f && Time < 15.f)
		{
			AddMovementInput(FVector::YAxisVector, 0.5f);
		}
		if (Time >= 6.5f && !bJumped)
		{
			Jump();
			bJumped = true;
		}
	}
	// Deliberately force one correction during a gust to exercise SavedMoves replay.
	if (HasAuthority() && !IsLocallyControlled() && Time >= 12.4f && !bCorrected)
	{
		SetActorLocation(GetActorLocation() + FVector(40.f, 0.f, 0.f));
		bCorrected = true;
		UE_LOG(LogTemp, Display, TEXT("WIND_TEST ForcedCorrection Time=%.3f"), Time);
	}
	if (IsLocallyControlled())
	{
		const int32 Sample = FMath::FloorToInt(Time * 4.f);
		if (Sample != LastSample)
		{
			LastSample = Sample;
			const TSharedPtr<FRootMotionSource> Source = GetCharacterMovement()->GetRootMotionSource(TEXT("PredictedWind"));
			const FVector Force = Source.IsValid() ? static_cast<FSORootMotionSource_Wind*>(Source.Get())->Force : FVector::ZeroVector;
			UE_LOG(LogTemp, Display, TEXT("WIND_TEST Sample Role=%s Time=%.3f X=%.3f Y=%.3f Z=%.3f Wind=%.3f Predicted=%d"),
				HasAuthority() ? TEXT("Host") : TEXT("Client"), Time, GetActorLocation().X, GetActorLocation().Y,
				GetActorLocation().Z, Force.X, Source.IsValid());
			if (Time >= 18.f)
			{
				UE_LOG(LogTemp, Display, TEXT("WIND_TEST Complete Role=%s"), HasAuthority() ? TEXT("Host") : TEXT("Client"));
				SetActorTickEnabled(false);
			}
		}
	}
}

ASOWindTestGameMode::ASOWindTestGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	bDelayedStart = true;
	DefaultPawnClass = ASOWindTestCharacter::StaticClass();
	GameStateClass = ASOGameState::StaticClass();
	PlayerStateClass = ASOMatchPlayerState::StaticClass();
	PlayerControllerClass = APlayerController::StaticClass();
}

void ASOWindTestGameMode::BeginPlay()
{
	Super::BeginPlay();
	AStaticMeshActor* Floor = GetWorld()->SpawnActor<AStaticMeshActor>(FVector(0.f, 0.f, -50.f), FRotator::ZeroRotator);
	Floor->SetMobility(EComponentMobility::Movable);
	Floor->SetReplicates(true);
	Floor->SetReplicateMovement(true);
	Floor->GetStaticMeshComponent()->SetIsReplicated(true);
	Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Floor->SetActorScale3D(FVector(400.f, 400.f, 1.f));
	Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
	GetWorld()->SpawnActor<ASOWindTestDirector>();
	UE_LOG(LogTemp, Display, TEXT("WIND_TEST Ready"));
}

void ASOWindTestGameMode::RestartPlayer(AController* Player)
{
	RestartPlayerAtTransform(Player, FTransform(FRotator::ZeroRotator, FVector(0.f, NextSpawn++ * 500.f, 100.f)));
}

void ASOWindTestGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasMatchStarted() && GetNumPlayers() == 2 && GetWorld()->GetTimeSeconds() > 3.f)
	{
		ASOGameState* State = GetGameState<ASOGameState>();
		State->SetMatchId(1);
		State->SetMatchStartTime(GetWorld()->GetTimeSeconds());
		StartMatch();
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOWindSourceReplayTest, "StickOn.Network.WindSourceReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOWindSourceReplayTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("No gust before first interval"), ASOWindDirector::GetGustFraction(3.f, 0.1f, 4.f, 1.f), 0.f);
	TestEqual(TEXT("Disabled gust"), ASOWindDirector::GetGustFraction(4.5f, 0.1f, 0.f, 1.f), 0.f);
	TestTrue(TEXT("Move crossing gust start integrates only exposure"),
		FMath::IsNearlyEqual(ASOWindDirector::GetGustFraction(4.05f, 0.1f, 4.f, 1.f), 0.5f, 0.0001f));
	TestTrue(TEXT("Move crossing gust end integrates only exposure"),
		FMath::IsNearlyEqual(ASOWindDirector::GetGustFraction(5.05f, 0.1f, 4.f, 1.f), 0.5f, 0.0001f));
	const float SplitExposure = 0.05f * ASOWindDirector::GetGustFraction(5.f, 0.05f, 4.f, 1.f)
		+ 0.05f * ASOWindDirector::GetGustFraction(5.05f, 0.05f, 4.f, 1.f);
	TestTrue(TEXT("Lost-packet combined interval equals individual moves"),
		FMath::IsNearlyEqual(0.1f * ASOWindDirector::GetGustFraction(5.05f, 0.1f, 4.f, 1.f), SplitExposure, 0.0001f));

	FSORootMotionSource_Wind Base;
	Base.Force = FVector(60.f, 0.f, 0.f);
	TUniquePtr<FRootMotionSource> Saved(Base.Clone());
	Base.Force = FVector(300.f, 0.f, 0.f);
	Base.SetTime(4.f);
	TestTrue(TEXT("Gust preserves source identity for network ID mapping"), Saved->Matches(&Base));
	TestFalse(TEXT("Changed gust force requires state reconciliation"), Saved->MatchesAndHasSameState(&Base));
	TestEqual(TEXT("Saved move keeps pre-gust force"), static_cast<FSORootMotionSource_Wind*>(Saved.Get())->Force.X, 60.0);
	TestTrue(TEXT("Correction can update an existing source"), Saved->UpdateStateFrom(&Base));
	TestEqual(TEXT("Correction transfers gust force"), static_cast<FSORootMotionSource_Wind*>(Saved.Get())->Force.X, 300.0);
	TestEqual(TEXT("No timer extension changes source duration"), Saved->Duration, -1.f);
	Base.Force = FVector::ZeroVector;
	TestTrue(TEXT("Shelter keeps source identity"), Saved->Matches(&Base));

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive WriteArchive(Writer, false);
	bool bSuccess = false;
	Base.NetSerialize(WriteArchive, nullptr, bSuccess);
	TestTrue(TEXT("Wind root motion serializes"), bSuccess);
	FSORootMotionSource_Wind Received;
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive ReadArchive(Reader, true);
	Received.NetSerialize(ReadArchive, nullptr, bSuccess);
	TestTrue(TEXT("Wind source survives network serialization"), bSuccess && Received.MatchesAndHasSameState(&Base));
	return true;
}
#endif
