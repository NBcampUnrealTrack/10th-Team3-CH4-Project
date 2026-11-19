#include "Environment/SOWaveDirector.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Data/SOLevelBalanceRow.h"
#include "Engine/World.h"
#include "Environment/SOEnvironmentLibrary.h"
#include "Environment/SOWaterRise.h"
#include "GameFramework/Character.h"
#include "GameMode/SOGameState.h"
#include "SOLogChannels.h"

ASOWaveDirector::ASOWaveDirector()
{
	PrimaryActorTick.bCanEverTick = true;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(2000.f));
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->ShapeColor = FColor::Cyan;
	SetRootComponent(Area);
}

void ASOWaveDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const ASOGameState* GameState = GetWorld()->GetGameState<ASOGameState>();
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaveDirector"));
	if (!GameState || !BalanceRow || BalanceRow->WaveInterval <= 0.f)
	{
		return;
	}

	if (MatchStartTime != GameState->GetMatchStartTime())
	{
		MatchStartTime = GameState->GetMatchStartTime();
		ResetWaves();
	}

	if (GameState->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		return;
	}

	const float MatchTime = GameState->GetMatchTime();
	const float Interval = BalanceRow->WaveInterval;

	const int32 UpcomingWave = FMath::FloorToInt((MatchTime + BalanceRow->WaveWarningTime) / Interval);
	if (UpcomingWave >= 1 && UpcomingWave > WarnedWave)
	{
		WarnedWave = UpcomingWave;
		const float HitTime = UpcomingWave * Interval;

		// 이미 지난 경고는 재생 안 함
		if (MatchTime < HitTime)
		{
			NextHitTime = HitTime;
			const float RemainingTime = HitTime - MatchTime;
			const float CrestZ = GetWaterZAtTime(HitTime) + BalanceRow->WaveHeight;
			const double HitServerTime = GameState->GetMatchStartTime() + HitTime;

			UE_LOG(LogSOEnvironment, Log, TEXT("Wave %d warning: %.1fs, crest %.0f"), UpcomingWave, RemainingTime, CrestZ);
			OnWaveWarning.Broadcast(UpcomingWave, HitServerTime, RemainingTime, CrestZ);
		}
	}

	const int32 ReachedWave = FMath::FloorToInt(MatchTime / Interval);
	if (ReachedWave >= 1 && ReachedWave > HitWave)
	{
		HitWave = ReachedWave;
		const float CrestZ = GetWaterZAtTime(MatchTime) + BalanceRow->WaveHeight;
		if (HasAuthority())
		{
			ApplyWave(ReachedWave, CrestZ, *BalanceRow);
		}
		OnWaveHit.Broadcast(ReachedWave, CrestZ);
	}
}

void ASOWaveDirector::Reset()
{
	Super::Reset();

	ResetWaves();
}

bool ASOWaveDirector::IsWarningActive() const
{
	const ASOGameState* GameState = GetWorld()->GetGameState<ASOGameState>();
	if (!GameState || GameState->GetMatchPhase() != ESOMatchPhase::InProgress || WarnedWave <= HitWave)
	{
		return false;
	}
	return GameState->GetMatchTime() < NextHitTime;
}

void ASOWaveDirector::ResetWaves()
{
	WarnedWave = 0;
	HitWave = 0;
	NextHitTime = 0.f;
}

void ASOWaveDirector::ApplyWave(int32 WaveIndex, float CrestZ, const FSOLevelBalanceRow& BalanceRow)
{
	FSOPushParams PushParams;
	PushParams.Source = ESOPushSource::Wave;
	PushParams.EventIndex = WaveIndex;
	PushParams.Displacement = GetActorForwardVector().GetSafeNormal2D() * BalanceRow.WavePushDistance;
	PushParams.Duration = BalanceRow.WavePushDuration;

	int32 PushedPawns = 0;
	int32 HeldPawns = 0;
	TArray<APawn*> Pawns;
	USOEnvironmentLibrary::GetAlivePawns(GetWorld(), Pawns);
	for (APawn* Pawn : Pawns)
	{
		FVector FeetLocation = Pawn->GetActorLocation();
		if (const ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			FeetLocation.Z -= Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		}

		// 파도 높이보다 위는 영향 없음
		if (FeetLocation.Z > CrestZ || !IsInArea(FeetLocation))
		{
			continue;
		}

		if (USOEnvironmentLibrary::PushPawn(Pawn, PushParams))
		{
			++PushedPawns;
		}
		else
		{
			++HeldPawns;
		}
	}

	int32 PushedBodies = 0;
	TArray<UPrimitiveComponent*> Bodies;
	USOEnvironmentLibrary::GetPhysicsBodies(GetWorld(), Area->GetComponentLocation(), Area->GetComponentQuat(), Area->GetScaledBoxExtent(), Bodies);
	USOEnvironmentLibrary::KeepBodiesNearPlayers(GetWorld(), Bodies, USOEnvironmentLibrary::GetHazardBodyRange(BalanceRow.HazardPlankPlayerRange));
	for (UPrimitiveComponent* Body : Bodies)
	{
		if (Body->Bounds.GetBox().Min.Z <= CrestZ && USOEnvironmentLibrary::PushComponent(Body, PushParams))
		{
			++PushedBodies;
		}
	}

	UE_LOG(LogSOEnvironment, Log, TEXT("Wave %d hit: crest %.0f, pushed %d pawns %d bodies, %d held"),
		WaveIndex, CrestZ, PushedPawns, PushedBodies, HeldPawns);
}

float ASOWaveDirector::GetPlankPlayerRange() const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaveDirector"));
	return USOEnvironmentLibrary::GetHazardBodyRange(BalanceRow ? BalanceRow->HazardPlankPlayerRange : 0.f);
}

bool ASOWaveDirector::IsInArea(const FVector& Location) const
{
	const FVector LocalLocation = Area->GetComponentTransform().InverseTransformPosition(Location);
	return FBox(-Area->GetUnscaledBoxExtent(), Area->GetUnscaledBoxExtent()).IsInsideOrOn(LocalLocation);
}

float ASOWaveDirector::GetWaterZAtTime(float Time) const
{
	return WaterRise ? WaterRise->GetWaterZAtTime(Time) : GetActorLocation().Z;
}
