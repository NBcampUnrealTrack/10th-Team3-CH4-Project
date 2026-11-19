#include "Environment/SOWindDirector.h"

#include "Components/BoxComponent.h"
#include "Data/SOLevelBalanceRow.h"
#include "Engine/World.h"
#include "Environment/SOEnvironmentLibrary.h"
#include "Environment/SOWaterRise.h"
#include "GameMode/SOGameState.h"
#include "GameFramework/Character.h"
#include "Player/Component/SOCharacterMovementComponent.h"
#include "SOLogChannels.h"

ASOWindDirector::ASOWindDirector()
{
	PrimaryActorTick.bCanEverTick = true;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(2000.f));
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->ShapeColor = FColor::White;
	SetRootComponent(Area);
}

void ASOWindDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const ASOGameState* GameState = GetWorld()->GetGameState<ASOGameState>();
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWindDirector"));
	if (!GameState || !BalanceRow)
	{
		return;
	}

	if (MatchStartTime != GameState->GetMatchStartTime())
	{
		MatchStartTime = GameState->GetMatchStartTime();
		EndGust();
		ResetGusts();
	}

	if (GameState->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		EndGust();
		return;
	}

	const float MatchTime = GameState->GetMatchTime();
	const float Interval = BalanceRow->GustInterval;
	if (Interval > 0.f)
	{
		const int32 UpcomingGust = FMath::FloorToInt((MatchTime + BalanceRow->GustWarningTime) / Interval);
		if (UpcomingGust >= 1 && UpcomingGust > WarnedGust)
		{
			WarnedGust = UpcomingGust;
			const float StartTime = UpcomingGust * Interval;
			if (MatchTime < StartTime)
			{
				NextGustTime = StartTime;
				const float RemainingTime = StartTime - MatchTime;
				UE_LOG(LogSOEnvironment, Log, TEXT("Gust %d warning: %.1fs"), UpcomingGust, RemainingTime);
				OnGustWarning.Broadcast(UpcomingGust, GameState->GetMatchStartTime() + StartTime, RemainingTime);
			}
		}

		const int32 ReachedGust = FMath::FloorToInt(MatchTime / Interval);
		if (ReachedGust >= 1 && ReachedGust > StartedGust)
		{
			const float SinceStart = MatchTime - ReachedGust * Interval;
			if (SinceStart < BalanceRow->GustDuration)
			{
				EndGust();
				StartedGust = ReachedGust;
				UE_LOG(LogSOEnvironment, Log, TEXT("Gust %d started"), ReachedGust);
				OnGustStarted.Broadcast(ReachedGust);
			}
		}

		if (IsGustActive() && MatchTime >= StartedGust * Interval + BalanceRow->GustDuration)
		{
			EndGust();
		}
	}

	if (!IsGustActive())
	{
		ApplyTimer = 0.f;
	}
	else if (HasAuthority())
	{
		ApplyTimer += DeltaSeconds;
		if (ApplyTimer >= ApplyInterval)
		{
			ApplyWind(ApplyTimer, *BalanceRow);
			ApplyTimer = 0.f;
		}
	}
}

void ASOWindDirector::Reset()
{
	Super::Reset();

	EndGust();
	ResetGusts();
}

bool ASOWindDirector::IsWarningActive() const
{
	const ASOGameState* GameState = GetWorld()->GetGameState<ASOGameState>();
	if (!GameState || GameState->GetMatchPhase() != ESOMatchPhase::InProgress || WarnedGust <= StartedGust)
	{
		return false;
	}
	return GameState->GetMatchTime() < NextGustTime;
}

float ASOWindDirector::GetWindScale(float Height) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWindDirector"));
	if (!BalanceRow)
	{
		return 0.f;
	}

	float Scale = 0.f;
	float BestStartHeight = TNumericLimits<float>::Lowest();
	for (const FSOWindTier& Tier : BalanceRow->WindTiers)
	{
		if (Tier.StartHeight <= Height && Tier.StartHeight >= BestStartHeight)
		{
			BestStartHeight = Tier.StartHeight;
			Scale = Tier.Scale;
		}
	}
	return Scale;
}

bool ASOWindDirector::IsSheltered(const FVector& Location, const AActor* IgnoredActor) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWindDirector"));
	if (!BalanceRow || BalanceRow->WindShelterDistance <= 0.f)
	{
		return false;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WindShelter), false);
	if (IgnoredActor)
	{
		QueryParams.AddIgnoredActor(IgnoredActor);

		TArray<AActor*> AttachedActors;
		IgnoredActor->GetAttachedActors(AttachedActors, true, true);
		QueryParams.AddIgnoredActors(AttachedActors);
	}

	// 바람 오는 쪽으로 트레이스. 물 충돌은 Visibility 무시라 물에 뜬 건 안 막힘
	const FVector Upwind = -GetActorForwardVector().GetSafeNormal2D();
	return GetWorld()->LineTraceTestByChannel(Location, Location + Upwind * BalanceRow->WindShelterDistance, ECC_Visibility, QueryParams);
}

void ASOWindDirector::ResetGusts()
{
	WarnedGust = 0;
	StartedGust = 0;
	EndedGust = 0;
	NextGustTime = 0.f;
	ApplyTimer = 0.f;
}

float ASOWindDirector::GetGustFraction(float Time, float MoveDuration, float Interval, float Duration)
{
	if (Interval <= 0.f || Duration <= 0.f || Time < Interval)
	{
		return 0.f;
	}
	Duration = FMath::Min(Duration, Interval);
	if (MoveDuration <= UE_SMALL_NUMBER)
	{
		return FMath::Fmod(Time, Interval) < Duration ? 1.f : 0.f;
	}
	// Integrate exposure so a recovered/lost packet crossing a gust boundary produces
	// the same displacement as the client's individual moves. The first gust is at Interval.
	const auto Exposure = [Interval, Duration](double EndTime)
	{
		const double SinceFirstGust = FMath::Max(0.0, EndTime - Interval);
		return FMath::FloorToDouble(SinceFirstGust / Interval) * Duration
			+ FMath::Min(FMath::Fmod(SinceFirstGust, static_cast<double>(Interval)), static_cast<double>(Duration));
	};
	return FMath::Clamp(static_cast<float>((Exposure(Time) - Exposure(static_cast<double>(Time) - MoveDuration)) / MoveDuration), 0.f, 1.f);
}

FVector ASOWindDirector::GetCharacterWindVelocityAtTime(const APawn* Pawn, float Time, float MoveDuration) const
{
	const FSOLevelBalanceRow* Row = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWindDirector"));
	if (!Pawn || !Row || !FMath::IsFinite(Time) || Time < 0.f)
	{
		return FVector::ZeroVector;
	}
	const FVector Location = Pawn->GetActorLocation();
	const float Scale = GetWindScale(Location.Z);
	const FBox LocalArea(-Area->GetUnscaledBoxExtent(), Area->GetUnscaledBoxExtent());
	if (Scale <= 0.f || (WaterRise && Location.Z < WaterRise->GetWaterZWithWaveAtTime(Time))
		|| !LocalArea.IsInsideOrOn(Area->GetComponentTransform().InverseTransformPosition(Location))
		|| IsSheltered(Location, Pawn))
	{
		return FVector::ZeroVector;
	}
	const float GustFraction = GetGustFraction(Time, MoveDuration, Row->GustInterval, Row->GustDuration);
	return GetActorForwardVector().GetSafeNormal2D() * Row->WindCharacterSpeed * Scale
		* Row->GustMultiplier * GustFraction;
}

void ASOWindDirector::EndGust()
{
	if (!IsGustActive())
	{
		return;
	}

	EndedGust = StartedGust;
	UE_LOG(LogSOEnvironment, Log, TEXT("Gust %d ended"), EndedGust);
	OnGustEnded.Broadcast(EndedGust);
}

void ASOWindDirector::ApplyWind(float DeltaSeconds, const FSOLevelBalanceRow& BalanceRow)
{
	const FVector Direction = GetActorForwardVector().GetSafeNormal2D();
	const float Multiplier = BalanceRow.GustMultiplier;

	FSOPushParams PushParams;
	PushParams.Source = ESOPushSource::Gust;
	PushParams.EventIndex = StartedGust;
	PushParams.DeltaSeconds = DeltaSeconds;

	auto IsUnderWater = [this](const FVector& Location)
	{
		return WaterRise && Location.Z < WaterRise->GetWaterZWithWaveAt(Location);
	};
	const FTransform AreaTransform = Area->GetComponentTransform();
	const FBox LocalArea(-Area->GetUnscaledBoxExtent(), Area->GetUnscaledBoxExtent());

	// 다음 적용까지 끊기지 않게 일정 속도로 밂
	FSOPushParams PawnParams = PushParams;
	PawnParams.Duration = DeltaSeconds + ApplyInterval;

	TArray<APawn*> Pawns;
	USOEnvironmentLibrary::GetAlivePawns(GetWorld(), Pawns);
	for (APawn* Pawn : Pawns)
	{
		// These characters apply wind inside CMC on both authority and owning client.
		// Keep the legacy path only for other pawn types, avoiding a second server push.
		const ACharacter* Character = Cast<ACharacter>(Pawn);
		if (Character && Cast<USOCharacterMovementComponent>(Character->GetCharacterMovement()))
		{
			continue;
		}
		const FVector Location = Pawn->GetActorLocation();
		const float Scale = GetWindScale(Location.Z);
		if (Scale <= 0.f || IsUnderWater(Location) || !LocalArea.IsInsideOrOn(AreaTransform.InverseTransformPosition(Location)) || IsSheltered(Location, Pawn))
		{
			continue;
		}

		PawnParams.Acceleration = Direction * BalanceRow.WindBaseAcceleration * Scale * Multiplier;
		PawnParams.Displacement = Direction * BalanceRow.WindCharacterSpeed * Scale * Multiplier * PawnParams.Duration;
		USOEnvironmentLibrary::PushPawn(Pawn, PawnParams);
	}

	TArray<UPrimitiveComponent*> Bodies;
	USOEnvironmentLibrary::GetPhysicsBodies(GetWorld(), Area->GetComponentLocation(), Area->GetComponentQuat(), Area->GetScaledBoxExtent(), Bodies);
	USOEnvironmentLibrary::KeepBodiesNearPlayers(GetWorld(), Bodies, USOEnvironmentLibrary::GetHazardBodyRange(BalanceRow.HazardPlankPlayerRange));
	for (UPrimitiveComponent* Body : Bodies)
	{
		const FVector Location = Body->GetComponentLocation();
		const float Scale = GetWindScale(Location.Z);
		if (Scale <= 0.f || IsUnderWater(Location) || IsSheltered(Location, Body->GetOwner()))
		{
			continue;
		}

		PushParams.Acceleration = Direction * BalanceRow.WindBaseAcceleration * Scale * Multiplier;
		USOEnvironmentLibrary::PushComponent(Body, PushParams);
	}
}
