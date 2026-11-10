#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Templates/Function.h"
#include "SOMaterial.generated.h"

class ACharacter;
class UCapsuleComponent;
class UPackageMap;
class UPrimitiveComponent;
class UStaticMeshComponent;
class USceneComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
struct FHitResult;

UENUM(BlueprintType)
enum class EMaterialState : uint8
{
	Free,
	Carried,
	Supported,
	Joined,
	Cantilever,
	PendingRelease
};

USTRUCT()
struct FMaterialRepState
{
	GENERATED_BODY()

	UPROPERTY()
	EMaterialState State = EMaterialState::Free;

	UPROPERTY()
	TObjectPtr<ACharacter> Leader = nullptr;

	UPROPERTY()
	FVector GrabLocalPoint = FVector::ZeroVector;
	FQuat CarryRotationOffset = FQuat::Identity;

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	FQuat Rotation = FQuat::Identity;

	UPROPERTY()
	double SampleTime = 0.0;

	UPROPERTY()
	uint32 StateRevision = 0;

	UPROPERTY()
	FVector CarryPreviewLocation = FVector::ZeroVector;

	UPROPERTY()
	FQuat CarryPreviewRotation = FQuat::Identity;

	UPROPERTY()
	bool bCarryPreviewBlocked = false;

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FMaterialRepState> : TStructOpsTypeTraitsBase2<FMaterialRepState>
{
	enum { WithNetSerializer = true };
};

USTRUCT(BlueprintType)
struct FSOJointRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	int32 EndIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	FName ItemID = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	float Durability = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	float MaxDurability = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	bool bUnbreakable = false;

	UPROPERTY(NotReplicated)
	TWeakObjectPtr<UPrimitiveComponent> AttachedTo;

	UPROPERTY(NotReplicated)
	FVector FacePoint = FVector::ZeroVector;

	UPROPERTY(NotReplicated)
	FVector FaceNormal = FVector::ZeroVector;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnJointsChanged);

UCLASS()
class CH4_API ASOMaterial : public AActor
{
	GENERATED_BODY()

public:
	ASOMaterial();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, Category = "Material")
	void SetState(EMaterialState NewState, ACharacter* NewLeader);

	UFUNCTION(BlueprintPure, Category = "Material")
	EMaterialState GetState() const { return RepState.State; }

	UFUNCTION(BlueprintPure, Category = "Material")
	ACharacter* GetLeader() const { return RepState.Leader.Get(); }

	UFUNCTION(BlueprintPure, Category = "Material")
	ACharacter* GetAssistant() const { return Assistant; }

	bool TryBeginCarryAt(ACharacter* Character, const FVector& LocalGrabPoint);
	void RotateCarryTarget(const ACharacter& Requester, float YawDegrees, float PitchDegrees);
	bool TryRelease(ACharacter* Requester, bool bForced);
	bool BeginSupport(ACharacter* Requester);
	bool EndSupport(ACharacter* Requester);
	bool TryGetSupporReachRatio(ACharacter* Requester, float MaxDistance, float& OutRatio) const;
	bool HasRider() const;

	bool GetEndLocation(int32 EndIndex, FVector& OutLocation) const;
	bool IsStaticJointFaceInContact(int32 EndIndex, UPrimitiveComponent* Surface,const FVector& FacePoint, const FVector& FaceNormal,double MaxGap) const;
	bool HasJoinAtEnd(int32 EndIndex) const;
	bool TryCommitStaticJoint(int32 EndIndex, FName ItemID, float MaxDurability, bool bUnbreakable,UPrimitiveComponent* Surface, const FVector& FacePoint,const FVector& FaceNormal, TFunctionRef<bool()> ConsumeMaterial);

	UFUNCTION(BlueprintPure, Category = "Joint")
	const TArray<FSOJointRecord>& GetJoints() const { return Joints; }

	UFUNCTION(BlueprintPure, Category = "Joint")
	int32 GetJointCount() const { return Joints.Num(); }

	UPROPERTY(BlueprintAssignable, Category = "Joint")
	FOnJointsChanged OnJointsChanged;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Material")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> CarryPreviewMesh;

	UPROPERTY(EditAnywhere, Category = "Material|Carry Preview")
	TObjectPtr<UMaterialInterface> CarryPreviewMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CarryPreviewMID;

	bool bLastPreviewBlocked = false;

	void RefreshCarryPreview();
	void UpdateCarryPreviewVisibility();

	UPROPERTY(ReplicatedUsing = OnRep_Material)
	FMaterialRepState RepState;

	UPROPERTY(Replicated)
	TObjectPtr<ACharacter> Assistant;

	UPROPERTY(ReplicatedUsing = OnRep_Joints)
	TArray<FSOJointRecord> Joints;

	UPROPERTY(EditDefaultsOnly, Category = "Joint")
	float JointSurfaceRadius = 15.f;

	UFUNCTION()
	void OnRep_Joints();

	void NotifyJointsChanged();

	UFUNCTION()
	void OnRep_Material();

	UFUNCTION()
	void OnMaterialHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);

	void ApplyCollision(EMaterialState State);
	void PublishPose(bool bForceUpdate);
	bool GetCarryTransform(ACharacter* Character, FTransform& OutTransform) const;
	void SetStateInternal(EMaterialState NewState, ACharacter* NewLeader, const FVector* NewGrabLocalPoint);
	FTransform MakeCarryTransform(const ACharacter& Character, const USceneComponent& Hand, 
		const FVector& LocalGrabPoint,
		const FQuat& TargetRotation) const;
	void SetMaterialPose(const FTransform& Transform);
	bool HasReleaseBlocker(const FTransform& Transform, bool& bNonPawnBlocker) const;
	bool IsReleasePathClear(const FTransform& From, const FVector& To) const;
	bool FindReleasePose(const FTransform& Desired, bool bForced, FTransform& OutTransform) const;
	void ReleaseFromPose(const FTransform& Transform);
	void EnterPendingRelease(const FTransform& Desired);
	void SlideOffPawn(const UCapsuleComponent& Capsule);
	void CheckSleepingPawnSupport();
	void UpdateClientPose(float DeltaSeconds);

	TOptional<FTransform> LastClearCarryPose;
	TWeakObjectPtr<UCapsuleComponent> LastPawnContact;
	double NextPawnSlideTime = 0.0;
	bool bWatchPawnContact = false;
	bool bWasAwake = false;
	double NextServerUpdate = 0.0;

	FTransform ClientBlendFrom = FTransform::Identity;
	FTransform ClientBlendTo = FTransform::Identity;
	double LastClientSampleTime = 0.0;
	uint32 LastClientRevision = 0;
	float ClientBlendDuration = 0.0f;
	float ClientBlendElapsed = 0.0f;
	bool bHasClientSample = false;

	FVector SupportedReachOffset = FVector::ZeroVector;
	FQuat CarryTargetRotation = FQuat::Identity;
};
