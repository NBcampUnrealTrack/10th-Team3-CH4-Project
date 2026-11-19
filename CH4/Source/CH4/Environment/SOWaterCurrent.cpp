#include "Environment/SOWaterCurrent.h"

#include "Components/BoxComponent.h"
#include "Data/SOLevelBalanceRow.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Environment/SOEnvironmentLibrary.h"
#include "Environment/SOFloatingDebris.h"
#include "Environment/SOWaterRise.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameMode/SOGameState.h"

ASOWaterCurrent::ASOWaterCurrent()
{
	PrimaryActorTick.bCanEverTick = true;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(2000.f));
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->ShapeColor = FColor::Blue;
	SetRootComponent(Area);
}

void ASOWaterCurrent::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const ASOGameState* GameState = GetWorld()->GetGameState<ASOGameState>();
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterCurrent"));
	if (!HasAuthority() || !GameState || !BalanceRow || !WaterRise)
	{
		return;
	}

	if (GameState->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		ApplyTimer = 0.f;
		return;
	}

	ApplyTimer += DeltaSeconds;
	if (ApplyTimer >= ApplyInterval)
	{
		ApplyCurrent(ApplyTimer, *BalanceRow);
		ApplyTimer = 0.f;
	}
}

void ASOWaterCurrent::ApplyCurrent(float DeltaSeconds, const FSOLevelBalanceRow& BalanceRow)
{
	const float WaterZ = WaterRise->GetWaterZWithWave();
	const FTransform AreaTransform = Area->GetComponentTransform();
	const FBox LocalArea(-Area->GetUnscaledBoxExtent(), Area->GetUnscaledBoxExtent());

	FSOPushParams PushParams;
	PushParams.Source = ESOPushSource::Current;
	PushParams.DeltaSeconds = DeltaSeconds;

	// 다음 적용까지 끊기지 않게 일정 속도로 밂
	FSOPushParams PawnParams = PushParams;
	PawnParams.Duration = DeltaSeconds + ApplyInterval;

	TArray<APawn*> Pawns;
	USOEnvironmentLibrary::GetAlivePawns(GetWorld(), Pawns);

	TArray<UPrimitiveComponent*> Bodies;
	USOEnvironmentLibrary::GetPhysicsBodies(GetWorld(), Area->GetComponentLocation(), Area->GetComponentQuat(), Area->GetScaledBoxExtent(), Bodies);
	USOEnvironmentLibrary::KeepBodiesNearPlayers(GetWorld(), Bodies, USOEnvironmentLibrary::GetHazardBodyRange(BalanceRow.HazardPlankPlayerRange));

	// 고정된 물체만 물살을 막음
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WaterCurrentFlow), false);
	for (const APawn* Pawn : Pawns)
	{
		QueryParams.AddIgnoredActor(Pawn);
	}
	for (const UPrimitiveComponent* Body : Bodies)
	{
		QueryParams.AddIgnoredActor(Body->GetOwner());
	}

	for (APawn* Pawn : Pawns)
	{
		const FVector Location = Pawn->GetActorLocation();
		const UPawnMovementComponent* Movement = Pawn->GetMovementComponent();
		const bool bInWater = Location.Z < WaterZ || (Movement && Movement->IsInWater());
		if (bInWater && LocalArea.IsInsideOrOn(AreaTransform.InverseTransformPosition(Location)))
		{
			const FVector Flow = GetFlow(Location, Pawn->GetSimpleCollisionRadius(), QueryParams, BalanceRow);
			PawnParams.Displacement = Flow * BalanceRow.CurrentSpeed * PawnParams.Duration;
			PawnParams.Acceleration = Flow * BalanceRow.CurrentAcceleration;
			USOEnvironmentLibrary::PushPawn(Pawn, PawnParams);
		}
	}

	for (UPrimitiveComponent* Body : Bodies)
	{
		const FBox Bounds = Body->Bounds.GetBox();
		if (Bounds.Min.Z >= WaterZ)
		{
			continue;
		}

		// 수평 속도를 물살 속도에 맞춰감 (한 번에 최대 가속도만큼)
		const FVector Flow = GetFlow(Body->GetComponentLocation(), Bounds.GetExtent().Size2D(), QueryParams, BalanceRow);
		const FVector Velocity = Body->GetPhysicsLinearVelocity();
		const FVector MissingVelocity = Flow * BalanceRow.CurrentSpeed - FVector(Velocity.X, Velocity.Y, 0.f);
		PushParams.Acceleration = MissingVelocity.GetClampedToMaxSize(BalanceRow.CurrentAcceleration * DeltaSeconds) / DeltaSeconds;
		if (!PushParams.Acceleration.IsNearlyZero())
		{
			USOEnvironmentLibrary::PushComponent(Body, PushParams);
		}
	}

	for (TActorIterator<ASOFloatingDebris> It(GetWorld()); It; ++It)
	{
		FVector LocalLocation = AreaTransform.InverseTransformPosition(It->GetActorLocation());
		if (LocalLocation.X <= LocalArea.Max.X)
		{
			continue;
		}

		// 상류 끝이 막혀 있으면 근처 빈자리로. 없으면 다음에 다시
		LocalLocation.X = LocalArea.Min.X;
		FVector Destination = AreaTransform.TransformPosition(LocalLocation);
		if (GetWorld()->FindTeleportSpot(*It, Destination, It->GetActorRotation()))
		{
			It->SetActorLocation(Destination, false, nullptr, ETeleportType::ResetPhysics);
		}
	}
}

FVector ASOWaterCurrent::GetFlow(const FVector& Location, float Radius, const FCollisionQueryParams& QueryParams, const FSOLevelBalanceRow& BalanceRow) const
{
	const FVector Direction = GetActorForwardVector().GetSafeNormal2D();
	FVector Flow = Direction;
	FHitResult Hit;

	// 상류 쪽이 가까이 막혀 있을수록 약하게. 물 충돌은 Visibility 무시함
	if (BalanceRow.CurrentShelterDistance > 0.f
		&& GetWorld()->LineTraceSingleByChannel(Hit, Location, Location - Direction * (Radius + BalanceRow.CurrentShelterDistance), ECC_Visibility, QueryParams))
	{
		Flow *= FMath::Clamp((Hit.Distance - Radius) / BalanceRow.CurrentShelterDistance, 0.f, 1.f);
	}

	// 앞이 벽이면 벽 따라 돌림. 거의 정면이면 가까운 모서리 쪽으로
	if (GetWorld()->LineTraceSingleByChannel(Hit, Location, Location + Direction * (Radius + BalanceRow.CurrentWallDistance), ECC_Visibility, QueryParams))
	{
		const FVector Along = FVector::CrossProduct(Hit.ImpactNormal.GetSafeNormal2D(), FVector::UpVector);
		float Side = FVector::DotProduct(Direction, Along);
		if (FMath::Abs(Side) < 0.3f && Hit.GetComponent())
		{
			Side = FVector::DotProduct(Location - Hit.GetComponent()->Bounds.Origin, Along);
		}
		Flow = Along * FMath::Sign(Side) * Flow.Size();
	}

	return Flow;
}
