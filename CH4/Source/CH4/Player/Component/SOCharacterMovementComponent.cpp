#include "Player/Component/SOCharacterMovementComponent.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Environment/SOEnvironmentLibrary.h"
#include "Environment/SOWindDirector.h"
#include "GameFramework/Character.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"

namespace
{
	class FSOClientPredictionData : public FNetworkPredictionData_Client_Character
	{
	public:
		explicit FSOClientPredictionData(const UCharacterMovementComponent& Movement)
			: FNetworkPredictionData_Client_Character(Movement) {}
		virtual FSavedMovePtr AllocateNewMove() override { return MakeShared<FSOSavedMove>(); }
	};
}

void FSOSavedMove::Clear()
{
	Super::Clear();
	WindSample = FSOWindMoveSample();
}

void FSOSavedMove::SetMoveFor(ACharacter* Character, float InDeltaTime, const FVector& NewAccel,
	FNetworkPredictionData_Client_Character& ClientData)
{
	Super::SetMoveFor(Character, InDeltaTime, NewAccel, ClientData);
	USOCharacterMovementComponent* Movement = CastChecked<USOCharacterMovementComponent>(Character->GetCharacterMovement());
	WindSample = Movement->CaptureWindSample();
	Movement->SetWindSample(WindSample);
}

void FSOSavedMove::PrepMoveFor(ACharacter* Character)
{
	// Super may prepare root motion immediately. Restore the historical sample first.
	CastChecked<USOCharacterMovementComponent>(Character->GetCharacterMovement())->SetWindSample(WindSample);
	Super::PrepMoveFor(Character);
}

bool FSOSavedMove::CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const
{
	const FSOSavedMove* Other = static_cast<const FSOSavedMove*>(NewMove.Get());
	// Combining distinct environment times can straddle a gust or a shelter boundary.
	if (WindSample.MatchId != Other->WindSample.MatchId || WindSample.MatchTime != Other->WindSample.MatchTime
		|| WindSample.bBlocked != Other->WindSample.bBlocked)
	{
		return false;
	}
	return Super::CanCombineWith(NewMove, Character, MaxDelta);
}

void FSONetworkMoveData::ClientFillNetworkMoveData(const FSavedMove_Character& ClientMove, ENetworkMoveType MoveType)
{
	Super::ClientFillNetworkMoveData(ClientMove, MoveType);
	const FSOSavedMove& Move = static_cast<const FSOSavedMove&>(ClientMove);
	WindMatchTime = Move.WindSample.MatchTime;
	WindMatchId = Move.WindSample.MatchId;
}

bool FSONetworkMoveData::Serialize(UCharacterMovementComponent& Movement, FArchive& Ar, UPackageMap* Map,
	ENetworkMoveType MoveType)
{
	const bool bSuccess = Super::Serialize(Movement, Ar, Map, MoveType);
	Ar << WindMatchTime;
	Ar << WindMatchId;
	return bSuccess && !Ar.IsError();
}

FSONetworkMoveDataContainer::FSONetworkMoveDataContainer()
{
	NewMoveData = &Moves[0];
	PendingMoveData = &Moves[1];
	OldMoveData = &Moves[2];
}

FSORootMotionSource_Wind::FSORootMotionSource_Wind()
{
	InstanceName = TEXT("PredictedWind");
	AccumulateMode = ERootMotionAccumulateMode::Additive;
	Priority = 4;
	Duration = -1.f;
	Force = FVector::ZeroVector;
	Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
}

FRootMotionSource* FSORootMotionSource_Wind::Clone() const { return new FSORootMotionSource_Wind(*this); }
UScriptStruct* FSORootMotionSource_Wind::GetScriptStruct() const { return StaticStruct(); }

bool FSORootMotionSource_Wind::Matches(const FRootMotionSource* Other) const
{
	return FRootMotionSource::Matches(Other);
}

bool FSORootMotionSource_Wind::MatchesAndHasSameState(const FRootMotionSource* Other) const
{
	return FRootMotionSource::MatchesAndHasSameState(Other)
		&& Force.Equals(static_cast<const FSORootMotionSource_Wind*>(Other)->Force, 0.1f);
}

bool FSORootMotionSource_Wind::UpdateStateFrom(const FRootMotionSource* Other, bool bMarkForSimulatedCatchup)
{
	if (!Matches(Other) || !FRootMotionSource::UpdateStateFrom(Other, bMarkForSimulatedCatchup))
	{
		return false;
	}
	Force = static_cast<const FSORootMotionSource_Wind*>(Other)->Force;
	return true;
}

void FSORootMotionSource_Wind::PrepareRootMotion(float SimulationTime, float MovementTickTime,
	const ACharacter& Character, const UCharacterMovementComponent& Movement)
{
	// Observers use the server's serialized force. Only authority and the owning player predict.
	if (Character.GetLocalRole() != ROLE_SimulatedProxy)
	{
		const USOCharacterMovementComponent* SOMovement = Cast<USOCharacterMovementComponent>(&Movement);
		Force = SOMovement ? SOMovement->CalculateWindVelocity(SimulationTime) : FVector::ZeroVector;
	}
	FRootMotionSource_ConstantForce::PrepareRootMotion(SimulationTime, MovementTickTime, Character, Movement);
}

USOCharacterMovementComponent::USOCharacterMovementComponent()
{
	SetNetworkMoveDataContainer(MoveDataContainer);
}

FNetworkPredictionData_Client* USOCharacterMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		const_cast<USOCharacterMovementComponent*>(this)->ClientPredictionData = new FSOClientPredictionData(*this);
	}
	return ClientPredictionData;
}

FSOWindMoveSample USOCharacterMovementComponent::CaptureWindSample() const
{
	FSOWindMoveSample Sample;
	const ASOGameState* State = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	if (CharacterOwner && State && State->GetMatchPhase() == ESOMatchPhase::InProgress)
	{
		Sample.MatchTime = State->GetMatchTime();
		Sample.MatchId = State->GetMatchId();
		const ASOMatchPlayerState* Player = CharacterOwner->GetPlayerState<ASOMatchPlayerState>();
		Sample.bBlocked = !Player || Player->IsDead() || USOEnvironmentLibrary::IsHoldingFixed(CharacterOwner);
	}
	return Sample;
}

void USOCharacterMovementComponent::PerformMovement(float DeltaSeconds)
{
	if (CharacterOwner && !CharacterOwner->bClientUpdating)
	{
		// Owning clients captured this in SetMoveFor; remote server pawns in MoveAutonomous.
		if (CharacterOwner->HasAuthority() && !bProcessingAutonomousMove)
		{
			WindSample = CaptureWindSample();
		}
		if (!GetRootMotionSource(TEXT("PredictedWind")).IsValid() && TActorIterator<ASOWindDirector>(GetWorld()))
		{
			ApplyRootMotionSource(MakeShared<FSORootMotionSource_Wind>());
		}
	}
	Super::PerformMovement(DeltaSeconds);
}

void USOCharacterMovementComponent::MoveAutonomous(float ClientTimeStamp, float DeltaTime,
	uint8 CompressedFlags, const FVector& NewAccel)
{
	if (CharacterOwner && CharacterOwner->HasAuthority())
	{
		WindSample = CaptureWindSample();
		if (const FSONetworkMoveData* Data = static_cast<const FSONetworkMoveData*>(GetCurrentNetworkMoveData()))
		{
			// Accept only recent times in this match. Force, shelter and immunity are always
			// evaluated by the server; no client-supplied velocity or immunity is trusted.
			if (Data->WindMatchId == WindSample.MatchId && FMath::IsFinite(Data->WindMatchTime)
				&& WindSample.MatchTime >= 0.f)
			{
				WindSample.MatchTime = FMath::Clamp(Data->WindMatchTime,
					FMath::Max(0.f, WindSample.MatchTime - 1.f), WindSample.MatchTime + 0.1f);
			}
		}
	}
	TGuardValue<bool> Guard(bProcessingAutonomousMove, true);
	Super::MoveAutonomous(ClientTimeStamp, DeltaTime, CompressedFlags, NewAccel);
}

FVector USOCharacterMovementComponent::CalculateWindVelocity(float MoveDuration) const
{
	const ASOGameState* State = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	if (!CharacterOwner || WindSample.bBlocked || WindSample.MatchTime < 0.f || !State
		|| State->GetMatchId() != WindSample.MatchId || State->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		return FVector::ZeroVector;
	}
	FVector WindVelocity = FVector::ZeroVector;
	for (TActorIterator<ASOWindDirector> It(GetWorld()); It; ++It)
	{
		WindVelocity += It->GetCharacterWindVelocityAtTime(CharacterOwner, WindSample.MatchTime, MoveDuration);
	}
	return WindVelocity;
}
