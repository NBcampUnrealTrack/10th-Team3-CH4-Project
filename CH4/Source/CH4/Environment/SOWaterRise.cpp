#include "Environment/SOWaterRise.h"

#include "Data/SOLevelBalanceRow.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Environment/SOWaveDirector.h"
#include "GameMode/SOGameState.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "WaterBodyOceanActor.h"
#include "WaterSubsystem.h"

ASOWaterRise::ASOWaterRise()
{
	PrimaryActorTick.bCanEverTick = true;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ASOWaterRise::BeginPlay()
{
	Super::BeginPlay();

	// 홍수 높이는 화면 물에 안 보여서 바다를 직접 올림
	for (TActorIterator<AWaterBodyOcean> It(GetWorld()); It; ++It)
	{
		Ocean = *It;
		OceanBaseZ = Ocean->GetActorLocation().Z;
		Ocean->GetRootComponent()->SetMobility(EComponentMobility::Movable);

		// 도시 전체를 덮는 충돌이라 옮길 때마다 겹침 갱신이 무거움. 겹침 이벤트는 안 씀
		Ocean->ForEachComponent<UPrimitiveComponent>(false, [](UPrimitiveComponent* Component)
		{
			Component->SetGenerateOverlapEvents(false);
		});
		break;
	}

	for (TActorIterator<ASOWaveDirector> It(GetWorld()); It; ++It)
	{
		WaveDirector = *It;
		break;
	}

	SetActorTickInterval(FloodUpdateInterval);
	SetFloodHeight(GetRiseHeight());

	LastWaveTime = GetMatchTime();
	UpdateWaveCollection(LastWaveTime);
}

void ASOWaterRise::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 파도는 바다 머티리얼이 그림. 바다는 수위만 따라감
	const float Height = GetRiseHeight();
	if (FMath::Abs(Height - FloodHeight) >= FloodUpdateStep || (Height <= 0.f && FloodHeight > 0.f))
	{
		SetFloodHeight(Height);
	}

	UpdateWaveCollection(GetMatchTime());
}

void ASOWaterRise::Reset()
{
	Super::Reset();

	SetFloodHeight(0.f);
}

float ASOWaterRise::GetRiseHeight() const
{
	return GetRiseHeightAtTime(GetMatchTime());
}

float ASOWaterRise::GetWaterZ() const
{
	return GetOceanBaseZ() + GetRiseHeight();
}

float ASOWaterRise::GetWaterZAtTime(float Time) const
{
	return GetOceanBaseZ() + GetRiseHeightAtTime(Time);
}

float ASOWaterRise::GetWaterZWithWave() const
{
	return GetWaterZWithWaveAtTime(GetMatchTime());
}

float ASOWaterRise::GetWaterZWithWaveAtTime(float Time) const
{
	return GetOceanBaseZ() + GetRiseHeightAtTime(Time) + GetSurgeHeightAtTime(Time);
}

float ASOWaterRise::GetWaterZWithWaveAt(const FVector& Location) const
{
	return GetWaterZWithWaveAtLocationTime(Location, GetMatchTime());
}

float ASOWaterRise::GetWaterZWithWaveAtLocationTime(const FVector& Location, float Time) const
{
	return GetOceanBaseZ() + GetRiseHeightAtTime(Time) + GetSurgeHeightAt(Location, Time);
}

float ASOWaterRise::GetSurgeHeightAt(const FVector& Location, float Time) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterRise"));
	if (!BalanceRow)
	{
		return 0.f;
	}

	const float Distance = GetWaveDistance(Location);
	return GetSurgeHeightAtTime(Time - CalcWaveDelay(Distance, *BalanceRow)) * CalcWaveScale(Distance, *BalanceRow);
}

float ASOWaterRise::GetWaveDelay(const FVector& Location) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterRise"));
	return BalanceRow ? CalcWaveDelay(GetWaveDistance(Location), *BalanceRow) : 0.f;
}

float ASOWaterRise::GetWaveScale(const FVector& Location) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterRise"));
	return BalanceRow ? CalcWaveScale(GetWaveDistance(Location), *BalanceRow) : 1.f;
}

FVector ASOWaterRise::GetWaveDirection() const
{
	return WaveDirector ? WaveDirector->GetWaveDirection() : GetActorForwardVector().GetSafeNormal2D();
}

float ASOWaterRise::GetWaveFrontDistance(int32 WaveIndex, float Time) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterRise"));
	if (!BalanceRow)
	{
		return 0.f;
	}

	const float Elapsed = Time - BalanceRow->WaveStartDelay - WaveIndex * BalanceRow->WaveInterval;
	return Elapsed * (Elapsed < 0.f ? BalanceRow->WaveSeaSpeed : BalanceRow->WaveSpeed);
}

float ASOWaterRise::GetRiseHeightAtTime(float Time) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterRise"));
	if (!BalanceRow)
	{
		return 0.f;
	}

	return CalcRiseHeight(Time, BalanceRow->WaterRiseStartSpeed, BalanceRow->WaterRiseSpeedStep, BalanceRow->WaterRiseStepInterval);
}

float ASOWaterRise::GetSurgeHeightAtTime(float Time) const
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterRise"));
	if (!BalanceRow || BalanceRow->WaveInterval <= 0.f || BalanceRow->WaveSurgeRiseTime <= 0.f || BalanceRow->WaveSurgeFallTime <= 0.f)
	{
		return 0.f;
	}

	// 파도 닿는 순간이 최고 높이
	const float WaveTime = Time - BalanceRow->WaveStartDelay;
	const int32 NearestWave = FMath::RoundToInt(WaveTime / BalanceRow->WaveInterval);
	if (NearestWave < 1)
	{
		return 0.f;
	}

	const float Offset = WaveTime - NearestWave * BalanceRow->WaveInterval;
	if (Offset < -BalanceRow->WaveSurgeRiseTime || Offset > BalanceRow->WaveSurgeFallTime)
	{
		return 0.f;
	}

	const float Alpha = Offset < 0.f ? 1.f + Offset / BalanceRow->WaveSurgeRiseTime : 1.f - Offset / BalanceRow->WaveSurgeFallTime;
	return BalanceRow->WaveHeight * FMath::SmoothStep(0.f, 1.f, Alpha);
}

float ASOWaterRise::GetWaveDistance(const FVector& Location) const
{
	return WaveDirector ? WaveDirector->GetWaveDistance(Location) : 0.f;
}

float ASOWaterRise::CalcWaveDelay(float Distance, const FSOLevelBalanceRow& BalanceRow)
{
	// 바다는 깊어서 빠름
	const float Speed = Distance < 0.f ? BalanceRow.WaveSeaSpeed : BalanceRow.WaveSpeed;
	return Speed > 0.f ? Distance / Speed : 0.f;
}

float ASOWaterRise::CalcWaveScale(float Distance, const FSOLevelBalanceRow& BalanceRow)
{
	if (Distance >= 0.f || BalanceRow.WaveSeaDistance <= 0.f)
	{
		return 1.f;
	}

	// 얕아질수록 높아짐. 처음 보이는 곳에선 서서히 나타남
	const float Alpha = 1.f + Distance / BalanceRow.WaveSeaDistance;
	if (Alpha <= 0.f)
	{
		return 0.f;
	}
	return FMath::Lerp(BalanceRow.WaveSeaHeightRatio, 1.f, Alpha) * FMath::SmoothStep(0.f, 0.2f, Alpha);
}

float ASOWaterRise::GetMatchTime() const
{
	const ASOGameState* GameState = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	return GameState ? GameState->GetMatchTime() : 0.f;
}

float ASOWaterRise::GetOceanBaseZ() const
{
	if (Ocean)
	{
		return OceanBaseZ;
	}
	if (const UWaterSubsystem* WaterSubsystem = UWaterSubsystem::GetWaterSubsystem(GetWorld()))
	{
		const float OceanBaseHeight = WaterSubsystem->GetOceanBaseHeight();
		if (OceanBaseHeight > TNumericLimits<float>::Lowest())
		{
			return OceanBaseHeight;
		}
	}
	return GetActorLocation().Z;
}

float ASOWaterRise::CalcRiseHeight(float Time, float StartSpeed, float SpeedStep, float StepInterval)
{
	if (Time <= 0.f)
	{
		return 0.f;
	}

	if (StepInterval <= 0.f)
	{
		return StartSpeed * Time;
	}

	const int32 CompletedSteps = FMath::FloorToInt(Time / StepInterval);
	const float CompletedHeight = StepInterval * (CompletedSteps * StartSpeed + SpeedStep * CompletedSteps * (CompletedSteps - 1) * 0.5f);
	const float CurrentSpeed = StartSpeed + SpeedStep * CompletedSteps;
	return CompletedHeight + CurrentSpeed * (Time - CompletedSteps * StepInterval);
}

void ASOWaterRise::SetFloodHeight(float Height)
{
	FloodHeight = Height;
	if (!Ocean)
	{
		return;
	}

	FVector Location = Ocean->GetActorLocation();
	Location.Z = OceanBaseZ + FMath::Max(Height, 0.f);
	Ocean->SetActorLocation(Location);

	// 게임 중엔 옮겨도 물 메시가 안 바뀌어서 직접 다시 계산
	if (UWaterSubsystem* WaterSubsystem = UWaterSubsystem::GetWaterSubsystem(GetWorld()))
	{
		WaterSubsystem->MarkAllWaterZonesForRebuild();
	}
}

void ASOWaterRise::UpdateWaveCollection(float Time)
{
	const FSOLevelBalanceRow* BalanceRow = Balance.GetRow<FSOLevelBalanceRow>(TEXT("SOWaterRise"));
	UMaterialParameterCollectionInstance* Collection = WaveCollection ? GetWorld()->GetParameterCollectionInstance(WaveCollection) : nullptr;
	if (!BalanceRow || !Collection)
	{
		return;
	}

	// 머티리얼도 같은 식으로 계산. 이전 시간은 움직임 번짐 방지용
	Collection->SetScalarParameterValue(TEXT("Time"), Time - BalanceRow->WaveStartDelay);
	Collection->SetScalarParameterValue(TEXT("PrevTime"), LastWaveTime - BalanceRow->WaveStartDelay);
	Collection->SetScalarParameterValue(TEXT("Interval"), BalanceRow->WaveInterval);
	Collection->SetScalarParameterValue(TEXT("Height"), BalanceRow->WaveHeight);
	Collection->SetScalarParameterValue(TEXT("RiseTime"), BalanceRow->WaveSurgeRiseTime);
	Collection->SetScalarParameterValue(TEXT("FallTime"), BalanceRow->WaveSurgeFallTime);
	Collection->SetScalarParameterValue(TEXT("Speed"), BalanceRow->WaveSpeed);
	Collection->SetScalarParameterValue(TEXT("SeaSpeed"), BalanceRow->WaveSeaSpeed);
	Collection->SetScalarParameterValue(TEXT("SeaDistance"), BalanceRow->WaveSeaDistance);
	Collection->SetScalarParameterValue(TEXT("SeaHeightRatio"), BalanceRow->WaveSeaHeightRatio);
	if (WaveDirector)
	{
		const FVector Origin = WaveDirector->GetWaveOrigin();
		const FVector Direction = WaveDirector->GetWaveDirection();
		Collection->SetVectorParameterValue(TEXT("Origin"), FLinearColor(Origin.X, Origin.Y, Origin.Z, 0.f));
		Collection->SetVectorParameterValue(TEXT("Direction"), FLinearColor(Direction.X, Direction.Y, 0.f, 0.f));
	}
	LastWaveTime = Time;
}
