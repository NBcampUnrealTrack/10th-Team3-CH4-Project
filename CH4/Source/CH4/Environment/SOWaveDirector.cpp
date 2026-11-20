#include "Environment/SOWaveDirector.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Data/SOLevelBalanceRow.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Environment/SOEnvironmentLibrary.h"
#include "Environment/SOWaterRise.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/SOGameState.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "SOLogChannels.h"
#include "WaterBodyOceanActor.h"

ASOWaveDirector::ASOWaveDirector()
{
	PrimaryActorTick.bCanEverTick = true;

	Area = CreateDefaultSubobject<UBoxComponent>(TEXT("Area"));
	Area->SetBoxExtent(FVector(2000.f));
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->ShapeColor = FColor::Cyan;
	SetRootComponent(Area);
}

void ASOWaveDirector::BeginPlay()
{
	Super::BeginPlay();

	if (CrestEffect && GetNetMode() != NM_DedicatedServer)
	{
		CrestComponent = UNiagaraFunctionLibrary::SpawnSystemAttached(CrestEffect, Area, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, false, false);
		if (CrestComponent)
		{
			CrestComponent->SetAbsolute(true, true, true);
		}
	}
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

	const float MatchTime = GameState->GetMatchTime();
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateEffects(MatchTime, *BalanceRow);
	}

	if (GameState->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		return;
	}

	const float Interval = BalanceRow->WaveInterval;
	const float WaveTime = MatchTime - BalanceRow->WaveStartDelay;

	const int32 UpcomingWave = FMath::FloorToInt((WaveTime + BalanceRow->WaveWarningTime) / Interval);
	if (UpcomingWave >= 1 && UpcomingWave > WarnedWave)
	{
		WarnedWave = UpcomingWave;
		const float HitTime = BalanceRow->WaveStartDelay + UpcomingWave * Interval;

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

	// 파도 구역 바다 쪽 끝에 닿은 순간
	const int32 ReachedWave = FMath::FloorToInt(WaveTime / Interval);
	if (ReachedWave >= 1 && ReachedWave > HitWave)
	{
		HitWave = ReachedWave;
		const float CrestZ = GetWaterZAtTime(MatchTime) + BalanceRow->WaveHeight;
		UE_LOG(LogSOEnvironment, Log, TEXT("Wave %d hit: crest %.0f"), ReachedWave, CrestZ);
		OnWaveHit.Broadcast(ReachedWave, CrestZ);
	}

	if (HasAuthority())
	{
		PushPassedPawns(MatchTime, *BalanceRow);
		PushPassedBodies(MatchTime, *BalanceRow);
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

FVector ASOWaveDirector::GetWaveOrigin() const
{
	return Area->GetComponentTransform().TransformPosition(FVector(-Area->GetUnscaledBoxExtent().X, 0.f, 0.f));
}

FVector ASOWaveDirector::GetWaveDirection() const
{
	return GetActorForwardVector().GetSafeNormal2D();
}

float ASOWaveDirector::GetWaveDistance(const FVector& Location) const
{
	return FVector::DotProduct(Location - GetWaveOrigin(), GetWaveDirection());
}

void ASOWaveDirector::ResetWaves()
{
	WarnedWave = 0;
	HitWave = 0;
	BodyWave = 0;
	ImpactWave = 0;
	BodyFrontDistance = 0.f;
	NextHitTime = 0.f;
	PushedWaves.Reset();
	Impacts.Reset();
}

void ASOWaveDirector::PushPassedPawns(float MatchTime, const FSOLevelBalanceRow& BalanceRow)
{
	FSOPushParams PushParams;
	PushParams.Source = ESOPushSource::Wave;
	PushParams.Displacement = GetWaveDirection() * BalanceRow.WavePushDistance;
	PushParams.Duration = BalanceRow.WavePushDuration;

	TArray<APawn*> Pawns;
	USOEnvironmentLibrary::GetAlivePawns(GetWorld(), Pawns);
	for (APawn* Pawn : Pawns)
	{
		FVector FeetLocation = Pawn->GetActorLocation();
		if (const ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			FeetLocation.Z -= Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		}
		if (!IsInArea(FeetLocation))
		{
			continue;
		}

		// 이 자리를 마루가 막 지나간 파도만
		const float Delay = WaterRise ? WaterRise->GetWaveDelay(FeetLocation) : 0.f;
		const float LocalTime = MatchTime - BalanceRow.WaveStartDelay - Delay;
		const int32 WaveIndex = FMath::FloorToInt(LocalTime / BalanceRow.WaveInterval);
		if (WaveIndex < 1 || LocalTime - WaveIndex * BalanceRow.WaveInterval > BalanceRow.WaveSurgeFallTime)
		{
			continue;
		}

		int32& PushedWave = PushedWaves.FindOrAdd(Pawn);
		if (PushedWave >= WaveIndex)
		{
			continue;
		}
		PushedWave = WaveIndex;

		// 마루보다 위는 영향 없음
		const float WaveScale = WaterRise ? WaterRise->GetWaveScale(FeetLocation) : 1.f;
		const float CrestZ = GetWaterZAtTime(BalanceRow.WaveStartDelay + WaveIndex * BalanceRow.WaveInterval + Delay) + BalanceRow.WaveHeight * WaveScale;
		if (FeetLocation.Z > CrestZ)
		{
			continue;
		}

		PushParams.EventIndex = WaveIndex;
		const bool bPushed = USOEnvironmentLibrary::PushPawn(Pawn, PushParams);
		UE_LOG(LogSOEnvironment, Log, TEXT("Wave %d reached %s: crest %.0f, %s"), WaveIndex, *GetNameSafe(Pawn), CrestZ, bPushed ? TEXT("pushed") : TEXT("held"));
	}
}

void ASOWaveDirector::PushPassedBodies(float MatchTime, const FSOLevelBalanceRow& BalanceRow)
{
	const int32 WaveIndex = FMath::FloorToInt((MatchTime - BalanceRow.WaveStartDelay) / BalanceRow.WaveInterval);
	if (WaveIndex < 1 || !WaterRise)
	{
		return;
	}

	if (WaveIndex != BodyWave)
	{
		BodyWave = WaveIndex;
		BodyFrontDistance = 0.f;
	}

	// 지난 틱 이후 마루가 지나간 띠만 검사
	const FVector Extent = Area->GetUnscaledBoxExtent();
	const float FrontDistance = FMath::Min(WaterRise->GetWaveFrontDistance(WaveIndex, MatchTime), Extent.X * 2.f);
	if (FrontDistance <= BodyFrontDistance)
	{
		return;
	}

	const float SliceStart = BodyFrontDistance - Extent.X;
	const float SliceEnd = FrontDistance - Extent.X;
	BodyFrontDistance = FrontDistance;

	const FTransform AreaTransform = Area->GetComponentTransform();
	const FVector SliceCenter = AreaTransform.TransformPosition(FVector((SliceStart + SliceEnd) * 0.5f, 0.f, 0.f));
	const FVector SliceExtent = FVector((SliceEnd - SliceStart) * 0.5f, Extent.Y, Extent.Z) * AreaTransform.GetScale3D();

	FSOPushParams PushParams;
	PushParams.Source = ESOPushSource::Wave;
	PushParams.EventIndex = WaveIndex;
	PushParams.Displacement = GetWaveDirection() * BalanceRow.WavePushDistance;
	PushParams.Duration = BalanceRow.WavePushDuration;

	const float CrestZ = GetWaterZAtTime(MatchTime) + BalanceRow.WaveHeight;
	TArray<UPrimitiveComponent*> Bodies;
	USOEnvironmentLibrary::GetPhysicsBodies(GetWorld(), SliceCenter, AreaTransform.GetRotation(), SliceExtent, Bodies);
	USOEnvironmentLibrary::KeepBodiesNearPlayers(GetWorld(), Bodies, USOEnvironmentLibrary::GetHazardBodyRange(BalanceRow.HazardPlankPlayerRange));
	for (UPrimitiveComponent* Body : Bodies)
	{
		if (Body->Bounds.GetBox().Min.Z <= CrestZ)
		{
			USOEnvironmentLibrary::PushComponent(Body, PushParams);
		}
	}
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

int32 ASOWaveDirector::GetPassingWave(float MatchTime, const FSOLevelBalanceRow& BalanceRow) const
{
	// 바다에 처음 보인 뒤 파도 구역을 다 지날 때까지
	const float SeaTime = BalanceRow.WaveSeaSpeed > 0.f ? BalanceRow.WaveSeaDistance / BalanceRow.WaveSeaSpeed : 0.f;
	const int32 WaveIndex = FMath::FloorToInt((MatchTime - BalanceRow.WaveStartDelay + SeaTime) / BalanceRow.WaveInterval);
	if (WaveIndex < 1 || !WaterRise)
	{
		return 0;
	}

	const float FrontDistance = WaterRise->GetWaveFrontDistance(WaveIndex, MatchTime);
	const float EndDistance = Area->GetUnscaledBoxExtent().X * 2.f + BalanceRow.WaveSpeed * BalanceRow.WaveSurgeFallTime;
	return FrontDistance >= -BalanceRow.WaveSeaDistance && FrontDistance <= EndDistance ? WaveIndex : 0;
}

void ASOWaveDirector::UpdateEffects(float MatchTime, const FSOLevelBalanceRow& BalanceRow)
{
	const int32 WaveIndex = GetPassingWave(MatchTime, BalanceRow);
	FVector ViewLocation;
	if (WaveIndex < 1 || !GetViewLocation(ViewLocation))
	{
		if (CrestComponent && CrestComponent->IsActive())
		{
			CrestComponent->Deactivate();
		}
		return;
	}

	if (WaveIndex != ImpactWave)
	{
		ImpactWave = WaveIndex;
		FindImpacts(WaveIndex, BalanceRow);
	}

	const FVector Direction = GetWaveDirection();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Direction);
	const float FrontDistance = WaterRise->GetWaveFrontDistance(WaveIndex, MatchTime);
	const FVector FrontPoint = GetWaveOrigin() + Direction * FrontDistance;
	const float Surge = WaterRise->GetSurgeHeightAt(FrontPoint, MatchTime);

	if (CrestComponent)
	{
		// 마루 선 중 보는 사람과 가까운 구간
		FVector CrestLocation = FrontPoint + Side * FVector::DotProduct(ViewLocation - FrontPoint, Side);
		CrestLocation.Z = GetWaterZAtTime(MatchTime) + Surge;
		CrestComponent->SetWorldLocationAndRotation(CrestLocation, Direction.Rotation());
		CrestComponent->SetVariableFloat(TEXT("Width"), CrestEffectWidth);
		CrestComponent->SetVariableFloat(TEXT("CrestHeight"), Surge);
		CrestComponent->SetVariableFloat(TEXT("FrontSpeed"), FrontDistance < 0.f ? BalanceRow.WaveSeaSpeed : BalanceRow.WaveSpeed);
		if (!CrestComponent->IsActive())
		{
			CrestComponent->Activate(true);
		}
	}

	// 시간 순으로 정렬돼 있음
	int32 Spawned = 0;
	while (Spawned < Impacts.Num() && Impacts[Spawned].Time <= MatchTime)
	{
		const FWaveImpact& Impact = Impacts[Spawned++];
		if (!ImpactEffect || MatchTime - Impact.Time > 1.f || FVector::DistSquared(Impact.Location, ViewLocation) > FMath::Square(ImpactEffectDistance))
		{
			continue;
		}

		UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ImpactEffect, Impact.Location, Impact.Normal.Rotation(),
			FVector::OneVector, true, true, ENCPoolMethod::AutoRelease);
		if (Component)
		{
			Component->SetVariableFloat(TEXT("CrestHeight"), Impact.Height);
		}
	}
	Impacts.RemoveAt(0, Spawned);
}

void ASOWaveDirector::FindImpacts(int32 WaveIndex, const FSOLevelBalanceRow& BalanceRow)
{
	Impacts.Reset();
	if (!WaterRise)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WaveImpacts), false);
	for (TActorIterator<AWaterBodyOcean> It(GetWorld()); It; ++It)
	{
		QueryParams.AddIgnoredActor(*It);
	}
	const FCollisionObjectQueryParams ObjectParams(ECC_WorldStatic);

	// 평소 수면 1m 위에서 진행 방향으로 벽 찾기
	const FVector Direction = GetWaveDirection();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Direction);
	const FVector Extent = Area->GetUnscaledBoxExtent();
	const float HitTime = BalanceRow.WaveStartDelay + WaveIndex * BalanceRow.WaveInterval;
	const float TraceZ = GetWaterZAtTime(HitTime) + 100.f;
	const float EndDistance = Extent.X * 2.f;
	const float Step = 800.f;
	const int32 LaneCount = FMath::FloorToInt(Extent.Y * 2.f / ImpactLaneSpacing) + 1;

	for (int32 Lane = 0; Lane < LaneCount; ++Lane)
	{
		const FVector LaneOrigin = GetWaveOrigin() + Side * (-Extent.Y + Lane * ImpactLaneSpacing);
		float Distance = -BalanceRow.WaveSeaDistance;
		for (int32 Trace = 0; Trace < 40 && Distance < EndDistance; ++Trace)
		{
			FVector Start = LaneOrigin + Direction * Distance;
			FVector End = LaneOrigin + Direction * EndDistance;
			Start.Z = End.Z = TraceZ;

			FHitResult Hit;
			if (!GetWorld()->LineTraceSingleByObjectType(Hit, Start, End, ObjectParams, QueryParams))
			{
				break;
			}

			const float WaveScale = Hit.bStartPenetrating ? 0.f : WaterRise->GetWaveScale(Hit.ImpactPoint);

			// 파고 절반보다 낮은 건 물이 넘어감
			const FVector Probe = Hit.ImpactPoint + FVector(0.f, 0.f, BalanceRow.WaveHeight * WaveScale * 0.5f);
			FHitResult TopHit;
			if (!Hit.bStartPenetrating && FVector::DotProduct(Hit.ImpactNormal, -Direction) > 0.3f
				&& GetWorld()->LineTraceSingleByObjectType(TopHit, Probe - Direction * 100.f, Probe + Direction * 100.f, ObjectParams, QueryParams))
			{
				FWaveImpact& Impact = Impacts.AddDefaulted_GetRef();
				Impact.Location = Hit.ImpactPoint;
				Impact.Normal = Hit.ImpactNormal;
				Impact.Time = HitTime + WaterRise->GetWaveDelay(Hit.ImpactPoint);
				Impact.Height = BalanceRow.WaveHeight * WaveScale;
			}

			// 건물 안은 건너뜀
			Distance = (Hit.bStartPenetrating ? Distance : FVector::DotProduct(Hit.ImpactPoint - LaneOrigin, Direction)) + Step;
		}
	}

	Impacts.Sort([](const FWaveImpact& A, const FWaveImpact& B) { return A.Time < B.Time; });
	UE_LOG(LogSOEnvironment, Log, TEXT("Wave %d impacts: %d"), WaveIndex, Impacts.Num());
}

bool ASOWaveDirector::GetViewLocation(FVector& OutLocation) const
{
	const APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	if (!PlayerController || !PlayerController->PlayerCameraManager)
	{
		return false;
	}

	OutLocation = PlayerController->PlayerCameraManager->GetCameraLocation();
	return true;
}
