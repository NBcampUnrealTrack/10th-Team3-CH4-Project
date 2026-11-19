#include "Environment/SOWaterRise.h"

#include "Data/SOLevelBalanceRow.h"
#include "Engine/World.h"
#include "GameMode/SOGameState.h"
#include "WaterSubsystem.h"

ASOWaterRise::ASOWaterRise()
{
	PrimaryActorTick.bCanEverTick = true;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ASOWaterRise::BeginPlay()
{
	Super::BeginPlay();

	SetFloodHeight(GetRiseHeight() + GetSurgeHeightAtTime(GetMatchTime()));
}

void ASOWaterRise::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	FloodUpdateTimer += DeltaSeconds;
	if (FloodUpdateTimer < FloodUpdateInterval)
	{
		return;
	}

	const float Height = GetRiseHeight() + GetSurgeHeightAtTime(GetMatchTime());
	if (FMath::Abs(Height - FloodHeight) >= FloodUpdateStep || (Height <= 0.f && FloodHeight > 0.f))
	{
		SetFloodHeight(Height);
	}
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
	return GetOceanBaseZ() + FloodHeight;
}

float ASOWaterRise::GetWaterZWithWaveAtTime(float Time) const
{
	return GetOceanBaseZ() + GetRiseHeightAtTime(Time) + GetSurgeHeightAtTime(Time);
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
	const int32 NearestWave = FMath::RoundToInt(Time / BalanceRow->WaveInterval);
	if (NearestWave < 1)
	{
		return 0.f;
	}

	const float Offset = Time - NearestWave * BalanceRow->WaveInterval;
	if (Offset < -BalanceRow->WaveSurgeRiseTime || Offset > BalanceRow->WaveSurgeFallTime)
	{
		return 0.f;
	}

	const float Alpha = Offset < 0.f ? 1.f + Offset / BalanceRow->WaveSurgeRiseTime : 1.f - Offset / BalanceRow->WaveSurgeFallTime;
	return BalanceRow->WaveHeight * FMath::SmoothStep(0.f, 1.f, Alpha);
}

float ASOWaterRise::GetMatchTime() const
{
	const ASOGameState* GameState = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	return GameState ? GameState->GetMatchTime() : 0.f;
}

float ASOWaterRise::GetOceanBaseZ() const
{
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
	FloodUpdateTimer = 0.f;
	if (UWaterSubsystem* WaterSubsystem = UWaterSubsystem::GetWaterSubsystem(GetWorld()))
	{
		WaterSubsystem->SetOceanFloodHeight(Height);
	}
}
