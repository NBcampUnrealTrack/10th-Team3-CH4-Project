#include "Environment/SOEnvironmentLibrary.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Environment/SOHoldInterface.h"
#include "Environment/SOJoinableInterface.h"
#include "Environment/SOPushableInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/RootMotionSource.h"
#include "GameMode/SOMatchPlayerState.h"
#include "Player/Character/SOPlayerCharacter.h"

bool USOEnvironmentLibrary::IsHoldingFixed(APawn* Pawn)
{
	// 파이프는 건물에 고정
	ASOPlayerCharacter* PlayerCharacter = Cast<ASOPlayerCharacter>(Pawn);
	if (PlayerCharacter && PlayerCharacter->GetState() == ECurrentPlayerState::HoldingPipe)
	{
		return true;
	}

	if (!Pawn || !Pawn->Implements<USOHoldInterface>())
	{
		return false;
	}

	UPrimitiveComponent* HeldComponent = ISOHoldInterface::Execute_GetHeldComponent(Pawn);
	if (!HeldComponent)
	{
		return false;
	}

	AActor* HeldActor = HeldComponent->GetOwner();
	if (HeldActor && HeldActor->Implements<USOJoinableInterface>())
	{
		return ISOJoinableInterface::Execute_IsJoined(HeldActor);
	}

	// 물리 시뮬 안 하는 건 고정 구조물로 봄
	return !HeldComponent->IsSimulatingPhysics();
}

bool USOEnvironmentLibrary::PushPawn(APawn* Pawn, const FSOPushParams& PushParams)
{
	if (!Pawn || IsHoldingFixed(Pawn))
	{
		return false;
	}

	if (Pawn->Implements<USOPushableInterface>()
		&& ISOPushableInterface::Execute_HandlePush(Pawn, PushParams, Cast<UPrimitiveComponent>(Pawn->GetRootComponent())))
	{
		return true;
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

	AActor* Owner = Component->GetOwner();
	if (Owner && Owner->Implements<USOPushableInterface>()
		&& ISOPushableInterface::Execute_HandlePush(Owner, PushParams, Component))
	{
		return true;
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
