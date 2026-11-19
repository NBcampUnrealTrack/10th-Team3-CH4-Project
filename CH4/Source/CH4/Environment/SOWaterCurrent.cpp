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
#include "WaterBodyComponent.h"
#include "WaterBodyOceanActor.h"

ASOWaterCurrent::ASOWaterCurrent()
{
	PrimaryActorTick.bCanEverTick = true;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(2000.f));
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->ShapeColor = FColor::Blue;
	SetRootComponent(Area);
}

void ASOWaterCurrent::BeginPlay()
{
	Super::BeginPlay();

	for (TActorIterator<AWaterBodyOcean> It(GetWorld()); It; ++It)
	{
		OceanBody = It->GetWaterBodyComponent();
		break;
	}

	BodyScanTimer = BodyScanInterval;
}

void ASOWaterCurrent::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const ASOGameState* GameState = GetWorld()->GetGameState<ASOGameState>();
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterCurrent"));
	if (!GameState || !BalanceRow || !WaterRise)
	{
		return;
	}

	// 잔해는 클라마다 따로 시뮬. 경기 전에도 떠다님
	// 파도는 위치마다 달라서 따로 더함
	WaveTime = GameState->GetMatchTime();
	const float WaterZ = WaterRise->GetWaterZAtTime(WaveTime);

	ApplyTimer += DeltaSeconds;
	if (ApplyTimer >= ApplyInterval)
	{
		TArray<APawn*> Pawns;
		if (HasAuthority() && GameState->GetMatchPhase() == ESOMatchPhase::InProgress)
		{
			USOEnvironmentLibrary::GetAlivePawns(GetWorld(), Pawns);
		}

		// 고정된 물체만 물살을 막음
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WaterCurrentFlow), false);
		for (const APawn* Pawn : Pawns)
		{
			QueryParams.AddIgnoredActor(Pawn);
		}

		UpdateDriftBodies(ApplyTimer, WaterZ, QueryParams, *BalanceRow);
		if (Pawns.Num() > 0)
		{
			PushPawns(Pawns, ApplyTimer, WaterZ, QueryParams, *BalanceRow);
		}
		ApplyTimer = 0.f;
	}

	ApplyDrift(DeltaSeconds, WaterZ, *BalanceRow);
}

void ASOWaterCurrent::PushPawns(const TArray<APawn*>& Pawns, float DeltaSeconds, float WaterZ, const FCollisionQueryParams& QueryParams, const FSOLevelBalanceRow& BalanceRow)
{
	const FTransform AreaTransform = Area->GetComponentTransform();
	const FBox LocalArea(-Area->GetUnscaledBoxExtent(), Area->GetUnscaledBoxExtent());

	// 다음 적용까지 끊기지 않게 일정 속도로 밂
	FSOPushParams PawnParams;
	PawnParams.Source = ESOPushSource::Current;
	PawnParams.DeltaSeconds = DeltaSeconds;
	PawnParams.Duration = DeltaSeconds + ApplyInterval;

	for (APawn* Pawn : Pawns)
	{
		const FVector Location = Pawn->GetActorLocation();
		const UPawnMovementComponent* Movement = Pawn->GetMovementComponent();
		const bool bInWater = Location.Z < WaterZ + WaterRise->GetSurgeHeightAt(Location, WaveTime) || (Movement && Movement->IsInWater());
		if (bInWater && LocalArea.IsInsideOrOn(AreaTransform.InverseTransformPosition(Location)))
		{
			const FVector Flow = GetFlow(Location, Pawn->GetSimpleCollisionRadius(), QueryParams, BalanceRow);
			PawnParams.Displacement = Flow * BalanceRow.CurrentSpeed * PawnParams.Duration;
			PawnParams.Acceleration = Flow * BalanceRow.CurrentAcceleration;
			USOEnvironmentLibrary::PushPawn(Pawn, PawnParams);
		}
	}
}

void ASOWaterCurrent::UpdateDriftBodies(float DeltaSeconds, float WaterZ, FCollisionQueryParams& QueryParams, const FSOLevelBalanceRow& BalanceRow)
{
	// 파도 마루까지는 물에 닿은 걸로 봄
	const float MaxWaveHeight = OceanBody ? OceanBody->GetMaxWaveHeight() : 0.f;
	auto GetTopZ = [this, WaterZ, MaxWaveHeight](const UPrimitiveComponent* Body)
	{
		return WaterZ + WaterRise->GetSurgeHeightAt(Body->Bounds.Origin, WaveTime) + MaxWaveHeight;
	};

	BodyScanTimer += DeltaSeconds;
	if (BodyScanTimer >= BodyScanInterval)
	{
		BodyScanTimer = 0.f;

		TArray<UPrimitiveComponent*> Bodies;
		USOEnvironmentLibrary::GetPhysicsBodies(GetWorld(), Area->GetComponentLocation(), Area->GetComponentQuat(), Area->GetScaledBoxExtent(), Bodies);
		USOEnvironmentLibrary::KeepBodiesNearPlayers(GetWorld(), Bodies, USOEnvironmentLibrary::GetHazardBodyRange(BalanceRow.HazardPlankPlayerRange));
		AreaBodies.Reset(Bodies.Num());
		AreaBodies.Append(Bodies);
	}

	for (const TWeakObjectPtr<UPrimitiveComponent>& AreaBody : AreaBodies)
	{
		UPrimitiveComponent* Body = AreaBody.Get();
		if (!Body || !Body->GetOwner() || !Body->IsSimulatingPhysics())
		{
			continue;
		}

		QueryParams.AddIgnoredActor(Body->GetOwner());

		// 복제되는 물체는 서버만 밂
		const AActor* BodyOwner = Body->GetOwner();
		if (BodyOwner->GetIsReplicated() && !BodyOwner->HasAuthority())
		{
			continue;
		}

		const bool bTracked = DriftBodies.ContainsByPredicate([Body](const FDriftBody& Drift) { return Drift.Component == Body; });
		if (!bTracked && Body->Bounds.GetBox().Min.Z < GetTopZ(Body))
		{
			FDriftBody& Drift = DriftBodies.AddDefaulted_GetRef();
			Drift.Component = Body;
			Drift.bDebris = BodyOwner->IsA<ASOFloatingDebris>();
		}
	}

	// 집어 들거나 물 밖에 걸린 건 뺌. 영역 밖으로 흘러가도 계속 밂
	DriftBodies.RemoveAll([&GetTopZ](const FDriftBody& Drift)
	{
		const UPrimitiveComponent* Body = Drift.Component.Get();
		return !Body || !Body->IsSimulatingPhysics() || Body->Bounds.GetBox().Min.Z >= GetTopZ(Body);
	});

	for (const FDriftBody& Drift : DriftBodies)
	{
		QueryParams.AddIgnoredActor(Drift.Component->GetOwner());
	}

	const FTransform AreaTransform = Area->GetComponentTransform();
	const FVector AreaExtent = Area->GetUnscaledBoxExtent();

	for (FDriftBody& Drift : DriftBodies)
	{
		UPrimitiveComponent* Body = Drift.Component.Get();
		const FVector Location = Body->GetComponentLocation();
		Drift.Flow = GetFlow(Location, Body->Bounds.GetBox().GetExtent().Size2D(), QueryParams, BalanceRow);

		// 얕은 곳은 파도가 약해짐
		FHitResult Ground;
		const bool bGround = GetWorld()->LineTraceSingleByChannel(Ground, Location, Location - FVector(0.f, 0.f, 10000.f), ECC_Visibility, QueryParams);
		Drift.WaterDepth = bGround ? FMath::Max(WaterZ - Ground.ImpactPoint.Z, 0.f) : 10000.f;

		ASOFloatingDebris* Debris = Cast<ASOFloatingDebris>(Body->GetOwner());
		if (!Debris)
		{
			continue;
		}

		const bool bSlow = Body->GetPhysicsLinearVelocity().Size2D() < BalanceRow.CurrentSpeed * 0.1f;
		Drift.StuckTime = bSlow ? Drift.StuckTime + DeltaSeconds : 0.f;

		// 하류로 나갔거나 오래 걸려 있으면 안 보일 때 상류 끝으로
		FVector LocalLocation = AreaTransform.InverseTransformPosition(Debris->GetActorLocation());
		const bool bOutside = LocalLocation.X > AreaExtent.X || FMath::Abs(LocalLocation.Y) > AreaExtent.Y;
		if ((!bOutside && Drift.StuckTime < DebrisStuckTime) || Debris->WasRecentlyRendered(0.5f))
		{
			continue;
		}

		LocalLocation.X = -AreaExtent.X;
		LocalLocation.Y = FMath::Clamp(LocalLocation.Y, -AreaExtent.Y, AreaExtent.Y);
		FVector Destination = AreaTransform.TransformPosition(LocalLocation);
		Destination.Z = WaterZ;
		if (GetWorld()->FindTeleportSpot(Debris, Destination, Debris->GetActorRotation()))
		{
			Debris->SetActorLocation(Destination, false, nullptr, ETeleportType::ResetPhysics);
			Drift.StuckTime = 0.f;
		}
	}
}

void ASOWaterCurrent::ApplyDrift(float DeltaSeconds, float WaterZ, const FSOLevelBalanceRow& BalanceRow) const
{
	if (DeltaSeconds <= 0.f)
	{
		return;
	}

	const float Gravity = -GetWorld()->GetGravityZ();
	const FVector WaveDirection = WaterRise->GetWaveDirection();

	for (const FDriftBody& Drift : DriftBodies)
	{
		UPrimitiveComponent* Body = Drift.Component.Get();
		if (!Body || !Body->IsSimulatingPhysics())
		{
			continue;
		}

		const FBox Bounds = Body->Bounds.GetBox();
		const float Surge = WaterRise->GetSurgeHeightAt(Bounds.GetCenter(), WaveTime);
		const float SurfaceZ = GetSurfaceZ(Bounds.GetCenter(), WaterZ + Surge, Drift.WaterDepth);
		const float Height = FMath::Max(Bounds.Max.Z - Bounds.Min.Z, 5.f);
		const float Submerged = FMath::Clamp((SurfaceZ - Bounds.Min.Z) / Height, 0.f, 1.f);
		if (Submerged <= 0.f)
		{
			continue;
		}

		// 파도가 지나가는 동안은 밀려드는 물에 잔해만 실려 감. 단파 유속 = 마루 속도 * 파고 / 전체 수심
		FVector FlowVelocity = Drift.Flow * BalanceRow.CurrentSpeed;
		if (Drift.bDebris && Surge > 1.f)
		{
			FlowVelocity += WaveDirection * BalanceRow.WaveSpeed * Surge / (Surge + Drift.WaterDepth);
		}

		// 수평 속도를 물살 속도에 맞춰감. 차이가 클수록 세게
		const FVector Velocity = Body->GetPhysicsLinearVelocity();
		const FVector MissingVelocity = FlowVelocity - FVector(Velocity.X, Velocity.Y, 0.f);
		FVector Acceleration = MissingVelocity * FMath::Min(WaterDrag, 1.f / DeltaSeconds);

		// 반쯤 잠기면 중력과 같은 부력. 높이 따라 감쇠 맞춤
		const float Stiffness = 2.f * Gravity / Height;
		Acceleration.Z = Stiffness * (SurfaceZ - Bounds.Min.Z) - Velocity.Z * 2.f * BuoyancyDampingRatio * FMath::Sqrt(Stiffness);
		Acceleration.Z = FMath::Min(Acceleration.Z, 2.f * Gravity);

		Body->AddForce(Acceleration, NAME_None, true);
		Body->AddTorqueInRadians(-Body->GetPhysicsAngularVelocityInRadians() * WaterAngularDamping, NAME_None, true);
	}
}

float ASOWaterCurrent::GetSurfaceZ(const FVector& Location, float WaterZ, float WaterDepth) const
{
	FWaveInfo WaveInfo;
	if (OceanBody && OceanBody->GetWaveInfoAtPosition(FVector(Location.X, Location.Y, WaterZ), WaterDepth, false, WaveInfo))
	{
		return WaterZ + WaveInfo.Height;
	}
	return WaterZ;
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
