#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "SOCharacterMovementComponent.generated.h"

// The environment time belongs to the move, not the frame in which it is received/replayed.
struct FSOWindMoveSample
{
	float MatchTime = -1.f;
	int32 MatchId = INDEX_NONE;
	bool bBlocked = true;
};

class FSOSavedMove : public FSavedMove_Character
{
public:
	using Super = FSavedMove_Character;
	FSOWindMoveSample WindSample;
	virtual void Clear() override;
	virtual void SetMoveFor(ACharacter* Character, float InDeltaTime, const FVector& NewAccel,
		FNetworkPredictionData_Client_Character& ClientData) override;
	virtual void PrepMoveFor(ACharacter* Character) override;
	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override;
};

struct FSONetworkMoveData : public FCharacterNetworkMoveData
{
	using Super = FCharacterNetworkMoveData;
	float WindMatchTime = -1.f;
	int32 WindMatchId = INDEX_NONE;
	virtual void ClientFillNetworkMoveData(const FSavedMove_Character& ClientMove, ENetworkMoveType MoveType) override;
	virtual bool Serialize(UCharacterMovementComponent& Movement, FArchive& Ar, UPackageMap* Map,
		ENetworkMoveType MoveType) override;
};

struct FSONetworkMoveDataContainer : public FCharacterNetworkMoveDataContainer
{
	FSONetworkMoveDataContainer();
	FSONetworkMoveData Moves[3];
};

// A stable source identity across base wind, gusts and shelter transitions. Force is state,
// unlike ConstantForce::Matches(), where changing Force/Duration invalidates network ID mapping.
USTRUCT()
struct CH4_API FSORootMotionSource_Wind : public FRootMotionSource_ConstantForce
{
	GENERATED_BODY()
	FSORootMotionSource_Wind();
	virtual FRootMotionSource* Clone() const override;
	virtual UScriptStruct* GetScriptStruct() const override;
	virtual bool Matches(const FRootMotionSource* Other) const override;
	virtual bool MatchesAndHasSameState(const FRootMotionSource* Other) const override;
	virtual bool UpdateStateFrom(const FRootMotionSource* Other, bool bMarkForSimulatedCatchup = false) override;
	virtual void PrepareRootMotion(float SimulationTime, float MovementTickTime, const ACharacter& Character,
		const UCharacterMovementComponent& Movement) override;
};

template<> struct TStructOpsTypeTraits<FSORootMotionSource_Wind> : TStructOpsTypeTraitsBase2<FSORootMotionSource_Wind>
{
	enum { WithNetSerializer = true, WithCopy = true };
};

UCLASS()
class CH4_API USOCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()
public:
	USOCharacterMovementComponent();
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	virtual void PerformMovement(float DeltaSeconds) override;
	virtual void MoveAutonomous(float ClientTimeStamp, float DeltaTime, uint8 CompressedFlags,
		const FVector& NewAccel) override;
	FSOWindMoveSample CaptureWindSample() const;
	void SetWindSample(const FSOWindMoveSample& Sample) { WindSample = Sample; }
	FVector CalculateWindVelocity(float MoveDuration) const;

private:
	FSOWindMoveSample WindSample;
	FSONetworkMoveDataContainer MoveDataContainer;
	bool bProcessingAutonomousMove = false;
};
