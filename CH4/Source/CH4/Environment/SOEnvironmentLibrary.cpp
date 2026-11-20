#include "Environment/SOEnvironmentLibrary.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/RootMotionSource.h"
#include "GameMode/SOMatchPlayerState.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "Player/Component/SOHoldingPipeComponent.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<float> CVarHazardPlankRange(
	TEXT("so.Hazard.PlankRange"),
	-1.f,
	TEXT("Distance (cm) from the nearest alive player within which wind/wave/current push physics bodies. ")
	TEXT("-1 = use DT_LevelBalance HazardPlankPlayerRange, 0 = no limit (push everything, for A/B perf tests)."),
	ECVF_Cheat);

bool USOEnvironmentLibrary::IsHoldingFixed(APawn* Pawn)
{
	// 파이프는 건물에 고정. 캐릭터 상태값은 복제가 안 돼서 컴포넌트 값으로 봄
	const ASOPlayerCharacter* PlayerCharacter = Cast<ASOPlayerCharacter>(Pawn);
	USOHoldingPipeComponent* HoldingPipe = PlayerCharacter ? PlayerCharacter->GetHoldingPipeComponent() : nullptr;
	return HoldingPipe && HoldingPipe->GetbHasPipe();
}

bool USOEnvironmentLibrary::PushPawn(APawn* Pawn, const FSOPushParams& PushParams)
{
	if (!Pawn || IsHoldingFixed(Pawn))
	{
		return false;
	}

	ACharacter* Character = Cast<ACharacter>(Pawn);
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return PushComponent(Cast<UPrimitiveComponent>(Pawn->GetRootComponent()), PushParams);
	}

	if (PushParams.Duration > 0.f && !PushParams.Displacement.IsNearlyZero())
	{
		const bool bWave = PushParams.Source == ESOPushSource::Wave;
		const FName InstanceName = bWave ? TEXT("WavePush")
			: PushParams.Source == ESOPushSource::Current ? TEXT("CurrentPush") : TEXT("WindPush");

		// 이미 밀고 있으면 값만 갱신 (지우고 다시 걸면 관성이 남아서 계속 빨라짐)
		const TSharedPtr<FRootMotionSource> Active = bWave ? nullptr : Movement->GetRootMotionSource(InstanceName);
		if (Active.IsValid() && !Active->Status.HasFlag(ERootMotionSourceStatusFlags::Finished))
		{
			FRootMotionSource_ConstantForce* ActivePush = static_cast<FRootMotionSource_ConstantForce*>(Active.Get());
			ActivePush->Force = PushParams.Displacement / PushParams.Duration;
			ActivePush->Duration = ActivePush->GetTime() + PushParams.Duration;
			return true;
		}
		Movement->RemoveRootMotionSource(InstanceName);

		// 파도: 일정 시간 수평 이동을 덮어써서 지정 거리만큼 밂
		// 바람·물살: 이동 속도에 더함. 중력은 그대로
		TSharedPtr<FRootMotionSource_ConstantForce> Push = MakeShared<FRootMotionSource_ConstantForce>();
		Push->InstanceName = InstanceName;
		Push->AccumulateMode = bWave ? ERootMotionAccumulateMode::Override : ERootMotionAccumulateMode::Additive;
		Push->Priority = bWave ? 5 : 4;
		Push->Force = PushParams.Displacement / PushParams.Duration;
		Push->Duration = PushParams.Duration;
		Push->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
		if (bWave)
		{
			Push->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
			Push->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
		}
		Movement->ApplyRootMotionSource(Push);
	}
	else if (PushParams.DeltaSeconds > 0.f && !PushParams.Acceleration.IsNearlyZero())
	{
		Movement->AddImpulse(PushParams.Acceleration * PushParams.DeltaSeconds, true);
	}
	return true;
}

bool USOEnvironmentLibrary::PushComponent(UPrimitiveComponent* Component, const FSOPushParams& PushParams)
{
	if (!Component || !Component->IsSimulatingPhysics())
	{
		return false;
	}

	FVector VelocityChange = PushParams.Acceleration * PushParams.DeltaSeconds;
	if (PushParams.Duration > 0.f)
	{
		VelocityChange += PushParams.Displacement / PushParams.Duration;
	}

	Component->AddImpulse(VelocityChange, NAME_None, true);
	return true;
}

void USOEnvironmentLibrary::GetAlivePawns(const UWorld* World, TArray<APawn*>& OutPawns)
{
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}

	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		const ASOMatchPlayerState* MatchPlayerState = Cast<ASOMatchPlayerState>(PlayerState);
		if (!MatchPlayerState || MatchPlayerState->IsDead())
		{
			continue;
		}

		if (APawn* Pawn = MatchPlayerState->GetPawn())
		{
			OutPawns.Add(Pawn);
		}
	}
}

void USOEnvironmentLibrary::GetPhysicsBodies(const UWorld* World, const FVector& Center, const FQuat& Rotation, const FVector& Extent, TArray<UPrimitiveComponent*>& OutComponents)
{
	if (!World)
	{
		return;
	}

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Center, Rotation, ObjectParams, FCollisionShape::MakeBox(Extent),
		FCollisionQueryParams(SCENE_QUERY_STAT(EnvironmentBodies), false));

	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Component = Overlap.GetComponent();
		if (Component && Component->IsSimulatingPhysics() && !Cast<APawn>(Component->GetOwner()))
		{
			OutComponents.AddUnique(Component);
		}
	}
}

float USOEnvironmentLibrary::GetHazardBodyRange(float BalanceRange)
{
	const float Override = CVarHazardPlankRange.GetValueOnGameThread();
	return Override >= 0.f ? Override : BalanceRange;
}

bool USOEnvironmentLibrary::IsNearAlivePlayer(const UWorld* World, const FBox& Bounds, float Range)
{
	if (Range <= 0.f)
	{
		return true;
	}

	TArray<APawn*> Pawns;
	GetAlivePawns(World, Pawns);
	if (Pawns.Num() == 0)
	{
		return true;
	}

	const float RangeSquared = FMath::Square(Range);
	for (const APawn* Pawn : Pawns)
	{
		if (Bounds.ComputeSquaredDistanceToPoint(Pawn->GetActorLocation()) <= RangeSquared)
		{
			return true;
		}
	}
	return false;
}

void USOEnvironmentLibrary::KeepBodiesNearPlayers(const UWorld* World, TArray<UPrimitiveComponent*>& InOutComponents, float Range)
{
	if (Range <= 0.f || InOutComponents.Num() == 0)
	{
		return;
	}

	TArray<APawn*> Pawns;
	GetAlivePawns(World, Pawns);
	if (Pawns.Num() == 0)
	{
		return;
	}

	const float RangeSquared = FMath::Square(Range);
	InOutComponents.RemoveAll([&Pawns, RangeSquared](const UPrimitiveComponent* Component)
	{
		const FBox Bounds = Component->Bounds.GetBox();
		for (const APawn* Pawn : Pawns)
		{
			if (Bounds.ComputeSquaredDistanceToPoint(Pawn->GetActorLocation()) <= RangeSquared)
			{
				return false;
			}
		}
		return true;
	});
}
