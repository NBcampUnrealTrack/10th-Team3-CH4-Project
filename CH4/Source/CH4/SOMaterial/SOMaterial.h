// ============================================================================
// SOMaterial.h  (판자 등 건축 자재)
//
// [통합 작업(integration/2026-11-11)에서 추가·변경된 부분]
//   - 물리 끌기 운반 (#pragma region PhysicsDrag) : 운반 중에도 물리를 유지하고 잡은 지점만 손 앞으로 당김
//       · 휠 거리(AdjustCarryDistance), 카메라 yaw 따라가기, 우클릭 기울기·Q/E 돌리기 유지(RotateCarryTarget)
//   - End 소켓이 없는 메시도 판자 끝을 계산 (GetEndLocation)
//   - 관대한 접촉 판정 (IsStaticJointFaceInContact, Joint|Contact 값)
//   - 두 번째 끝 접합 허용(Joined), 폼 고정(TryCommitFoamJoint / CanJoinToSurface / CanAcceptJoint)
//
// [연결된 곳]
//   - USOMaterialInteractionComponent : 잡기·놓기·지지·회전·거리 요청을 서버에서 이 클래스로 전달
//   - USOBondGunComponent             : 폼이 충분히 뭉치면 TryCommitFoamJoint 호출
//   - ASOPlayerCharacter의 "GrabPoint" 태그 컴포넌트 : 운반 기준점(손 위치)
//
// [네트워크]
//   물리와 상태 변경은 서버만. 클라이언트는 RepState(위치·상태)를 받아 보간해서 그린다.
//
// [에디터에서 조절]
//   BP_PlankTest > Class Defaults > Material|Drag, Joint|Contact
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Templates/Function.h"
#include "Engine/NetSerialization.h"
#include "SOMaterial.generated.h"

class ACharacter;
class UBoxComponent;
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

// 접합 방식. 파도는 본드 접합만 풀고 못 접합은 남긴다
UENUM(BlueprintType)
enum class ESOJointMethod : uint8
{
	Bond,
	Nail
};

USTRUCT(BlueprintType)
struct FSOJointRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	int32 EndIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	ESOJointMethod Method = ESOJointMethod::Bond;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	FName ItemID = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	float Durability = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	float MaxDurability = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	bool bUnbreakable = false;

	// 판자 안에서 접합마다 다른 번호. 못 머리(FSONailMark)가 어느 접합에 속하는지 가리킨다
	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	int32 JointId = 0;

	// 붙은 대상: 벽·바닥(정적) 또는 이미 고정된 다른 판자의 메시 (서버 전용)
	UPROPERTY(NotReplicated)
	TWeakObjectPtr<UPrimitiveComponent> AttachedTo;

	UPROPERTY(NotReplicated)
	FVector FacePoint = FVector::ZeroVector;

	UPROPERTY(NotReplicated)
	FVector FaceNormal = FVector::ZeroVector;
};

// 판자에 박힌 못 하나의 머리 위치 (판자 기준 좌표). 모두에게 복제해서 못 머리를 그린다
USTRUCT()
struct FSONailMark
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize10 LocalPosition = FVector::ZeroVector;

	// 못이 들어간 면의 바깥 방향 (판자 기준, 스케일 제외)
	UPROPERTY()
	FVector_NetQuantizeNormal LocalNormal = FVector::UpVector;

	// 이 못이 만든 접합 (FSOJointRecord::JointId). 그 접합이 사라지면 못 머리도 지운다
	UPROPERTY()
	int32 JointId = 0;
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
	// 마우스 휠: 들고 있는 판자를 손 앞에서 DeltaCm만큼 멀리(+)/가까이(-)
	void AdjustCarryDistance(const ACharacter& Requester, float DeltaCm);
	bool TryRelease(ACharacter* Requester, bool bForced);
	bool BeginSupport(ACharacter* Requester);
	bool EndSupport(ACharacter* Requester);
	bool TryGetSupporReachRatio(ACharacter* Requester, float MaxDistance, float& OutRatio) const;
	bool HasRider() const;

	bool GetEndLocation(int32 EndIndex, FVector& OutLocation) const;
	bool IsStaticJointFaceInContact(int32 EndIndex, UPrimitiveComponent* Surface,const FVector& FacePoint, const FVector& FaceNormal,double MaxGap) const;
	bool HasJoinAtEnd(int32 EndIndex) const;
	bool TryCommitStaticJoint(int32 EndIndex, FName ItemID, float MaxDurability, bool bUnbreakable,UPrimitiveComponent* Surface, const FVector& FacePoint,const FVector& FaceNormal, TFunctionRef<bool()> ConsumeMaterial,
		ESOJointMethod Method = ESOJointMethod::Bond);

	// 폼(본드건) 접합: 판자 끝이 아니라 폼이 뭉친 임의의 지점에서 판자를 정적 표면에 고정한다.
	// 접합 기록은 그 지점에서 가까운(아직 안 붙은) 끝 번호로 남긴다. 두 번 붙으면 Joined.
	// 네일건도 이 함수로 고정한다 (Method = Nail)
	bool TryCommitFoamJoint(UPrimitiveComponent* Surface, const FVector& FoamPoint, const FVector& FaceNormal,
		FName ItemID, float MaxDurability, bool bUnbreakable, TFunctionRef<bool()> ConsumeMaterial,
		ESOJointMethod Method = ESOJointMethod::Bond);

	// ── 파도 ──
	// (서버) 파도가 닿은 판자 처리. 파도 영역 안이고 아래쪽이 마루 높이(CrestZ) 이하인 판자가 대상.
	//   - 들고 있거나 받치고 있던 판자는 손에서 놓친다
	//   - 본드 접합은 모두 풀리고 못 접합은 남는다. 접합이 하나도 안 남으면 물리로 떨어진다
	//   - 새로 물리가 켜진 판자는 파도 방향으로 날아간다
	//   - 마지막에 구조를 한 번 다시 검사한다 (풀린 판자에 기대던 판자는 연쇄로 떨어짐)
	// 파도 디렉터의 OnWaveHit 를 USOPlankWaveSubsystem 이 받아 부른다
	// LaunchRange: 살아 있는 플레이어 누구에게서도 이보다 먼 판자는 날려 보내지 않는다 (놓치기·본드 풀림은 그대로). 0 이하 = 제한 없음
	static void ApplyWaveHit(UWorld* World, const UBoxComponent* Area, const FVector& WaveDirection, float CrestZ, float LaunchRange = 0.f);

	// 정적 표면이 접합 대상이 될 수 있는지 (Static, 판자 아님, NoJoint 태그 없음, 판자와 충돌)
	bool CanJoinToSurface(const UPrimitiveComponent* Surface) const;

	// 판자가 지금 접합을 더 받을 수 있는 상태인지
	bool CanAcceptJoint() const;

	// ── 해체 (E 길게) ──
	// 고정된(Cantilever/Joined) 판자인지. 클라이언트도 복제된 상태로 판단할 수 있다
	bool IsDismantleTarget() const;

	// 지금 해체할 수 있는지: 고정된 판자면 된다 (위에 사람이 있어도 해체되고, 그 사람은 같이 떨어진다)
	bool CanDismantle() const { return IsDismantleTarget(); }

	// (서버) 접합을 모두 풀고 판자를 긴 축 방향으로 ShortenRatio만큼 줄여 Free로 떨어뜨린다.
	// 이미 MaxShortenCount번 해체한 판자면 파손(제거)한다
	void Dismantle();

	// 지금까지 해체된 횟수
	UFUNCTION(BlueprintPure, Category = "Material|Dismantle")
	int32 GetDismantleCount() const { return DismantleCount; }

	// 다음 해체에서 부서지는지 (HUD 안내용)
	UFUNCTION(BlueprintPure, Category = "Material|Dismantle")
	bool WillBreakOnDismantle() const { return DismantleCount >= MaxShortenCount; }

	UFUNCTION(BlueprintPure, Category = "Material|Dismantle")
	int32 GetMaxShortenCount() const { return MaxShortenCount; }

	// (서버) 방금 만든 접합에 속하는 못 머리를 남긴다 (못이 들어간 자리. 다른 판자 표면 위일 수도 있음).
	// 그 접합이 사라지면 못 머리도 지워진다
	void AddNailMark(const FVector& WorldPoint, const FVector& WorldNormal);

	// ── 판자끼리 고정 ──
	// 다른 판자를 붙일 수 있는 받침인지: 벽·바닥이나 다른 판자에 고정된 상태
	bool IsFixedAnchor() const { return IsDismantleTarget() && Joints.Num() > 0; }

	// (서버) Removed 판자가 없어지면 벽·바닥까지 접합이 이어지지 않게 되는 고정 판자들 (Removed 제외)
	static TArray<ASOMaterial*> ComputeCollapse(UWorld* World, const ASOMaterial* Removed);

	// (서버) Removed 판자가 사라진 뒤 구조를 다시 검사한다: 끊긴 접합은 지우고,
	// 벽·바닥까지 이어지지 않는 판자는 떨어뜨린다 (폼·못 머리도 정리)
	static void RevalidateStructures(UWorld* World, const ASOMaterial* Removed);

	UStaticMeshComponent* GetMeshComponent() const { return MeshComponent; }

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

	// 판자 종류(길이) 후보. 서버가 스폰될 때 하나를 골라 MeshComponent에 넣는다. 비어 있으면 MeshComponent 메시 그대로
	UPROPERTY(EditDefaultsOnly, Category = "Material|Variant")
	TArray<TObjectPtr<UStaticMesh>> MeshVariants;

	// 물리 질량(kg). 0이면 메시 부피로 자동 계산 (긴 판자 약 16kg, 짧은 판자 약 9kg).
	// 캐릭터는 밟고 선 물체를 자기 무게(100kg)로 누르는데(CMC StandingDownwardForce), 판자가 가벼우면
	// 그 힘에 시소처럼 튀어 날아간다. 운반·바람·미끄러짐은 질량과 무관하게 계산하므로 이 값은 캐릭터와의 상호작용에만 영향
	UPROPERTY(EditDefaultsOnly, Category = "Material|Physics", meta = (ClampMin = "0"))
	float PhysicsMassKg = 120.0f;

	void ApplyPhysicsMass();

	// 파도에 풀려 물리가 켜진 판자가 받는 속도 (cm/s). 수평은 파도 디렉터가 물리 판자를 미는 속도
	// (WavePushDistance / WavePushDuration = 100 / 0.25)와 같게 맞춘다
	UPROPERTY(EditDefaultsOnly, Category = "Material|Wave", meta = (ClampMin = "0"))
	float WaveLaunchSpeed = 400.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Material|Wave", meta = (ClampMin = "0"))
	float WaveLaunchUpSpeed = 150.0f;

	// 본드 접합만 지운다. 지운 게 있으면 true
	bool RemoveBondJoints();

	// 고른 후보 번호 (INDEX_NONE = 아직 안 고름). 위치 복제를 끈 액터라 메시도 번호로 복제한다
	UPROPERTY(ReplicatedUsing = OnRep_MeshVariant)
	int8 MeshVariant = INDEX_NONE;

	UFUNCTION()
	void OnRep_MeshVariant();

	void ApplyMeshVariant();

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

	// ── 접합 접촉 판정 (관대하게) ─────────────────────────────────
	// 판자 끝(End 소켓 주변 3점) 중 하나라도 표면에서 이 거리(cm) 안이면 "닿았다"고 본다.
	// 모서리만 걸쳐도 접합되도록 기본값을 넉넉하게 둔다
	UPROPERTY(EditDefaultsOnly, Category = "Joint|Contact", meta = (ClampMin = "0.0"))
	float JoinContactDistance = 15.f;

	// 끝면 3점 중 몇 점이 닿아야 하는지 (1 = 모서리 하나만 닿아도 됨, 이전 값 2)
	UPROPERTY(EditDefaultsOnly, Category = "Joint|Contact", meta = (ClampMin = "1", ClampMax = "3"))
	int32 JoinMinContactSamples = 1;

	// 닿은 면의 기울기 허용. 조준한 면 방향과 이 값 이상 비슷하면 같은 면으로 본다 (0.7 ≈ 45도, 이전 0.98 ≈ 11도)
	UPROPERTY(EditDefaultsOnly, Category = "Joint|Contact", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JoinNormalDotMin = 0.7f;

	// ── 해체 ──
	// 해체할 때마다 긴 축 길이에 곱하는 비율 (0.75 = 25% 짧아짐)
	UPROPERTY(EditDefaultsOnly, Category = "Material|Dismantle", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float ShortenRatio = 0.75f;

	// 짧아지며 해체되는 최대 횟수. 이만큼 해체된 판자를 또 해체하면 부서진다
	UPROPERTY(EditDefaultsOnly, Category = "Material|Dismantle", meta = (ClampMin = "0"))
	int32 MaxShortenCount = 2;

	UPROPERTY(Replicated)
	uint8 DismantleCount = 0;

	// 해체로 바뀐 스케일. 위치 복제를 끈 액터라 스케일을 따로 복제한다 (0이면 바뀐 적 없음)
	UPROPERTY(ReplicatedUsing = OnRep_PieceScale)
	FVector_NetQuantize100 PieceScale = FVector::ZeroVector;

	UFUNCTION()
	void OnRep_PieceScale();

	// ── 박힌 못 표시 ──
	UPROPERTY(ReplicatedUsing = OnRep_NailMarks)
	TArray<FSONailMark> NailMarks;

	// 못 머리 모양 (기본: 엔진 원통을 납작하게) / 머티리얼 (기본: /Game/Stick_On/Tools/NailGun/M_NailMetal)
	UPROPERTY(EditDefaultsOnly, Category = "Joint|Visual")
	TObjectPtr<UStaticMesh> NailHeadMesh;

	UPROPERTY(EditDefaultsOnly, Category = "Joint|Visual")
	TObjectPtr<UMaterialInterface> NailHeadMaterial;

	// 엔진 원통(지름·높이 100cm) 기준 스케일. 0.025 = 지름 2.5cm, Z 0.006 = 두께 0.6cm
	UPROPERTY(EditDefaultsOnly, Category = "Joint|Visual")
	FVector NailHeadScale = FVector(0.025, 0.025, 0.006);

	// 판자에 붙어 움직이는 못 머리 인스턴스. 판자 스케일은 따라가지 않는다 (짧아져도 못이 찌그러지지 않게)
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> NailHeadInstances;

	UFUNCTION()
	void OnRep_NailMarks();

	void RefreshNailHeads();

	// 없어진 접합에 속한 못 머리를 지운다
	void PruneNailMarks();

	// 다음에 쓸 접합 번호 (서버)
	int32 NextJointId = 1;

	// 받침이 사라져 떨어진다 (서버): 접합·못 머리·폼을 지우고 그 자리에서 물리를 켠다.
	// 같이 떨어지는 판자끼리 겹쳐 튕기지 않게 잠깐 판자끼리 충돌을 끈다
	void CollapseFromStructure();
	void RestorePlankCollision();
	FTimerHandle CollapseCollisionTimer;

	// 판자끼리 충돌을 끄는 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "Joint|Collapse", meta = (ClampMin = "0.0"))
	float CollapseNoCollideTime = 0.3f;

	// 판자 가운데를 유지한 채 긴 축만 ShortenRatio만큼 줄인다 (서버)
	void ShortenAlongLongAxis();

	// 해체 직후 판자를 반드시 Free(물리)로 놓는다. 겹치면 PushDirection으로 조금씩 밀어 빈 자리를 찾는다 (서버)
	void ReleaseAfterDismantle(const FVector& PushDirection);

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
	bool FindDepenetratedReleasePose(const FTransform& Desired, float MaxDistance, FTransform& OutTransform) const;
	bool FindReleasePose(const FTransform& Desired, bool bForced, FTransform& OutTransform) const;
	void ReleaseFromPose(const FTransform& Transform);
	void EnterPendingRelease(const FTransform& Desired);
	void SlideOffPawn(const UCapsuleComponent& Capsule);
	void CheckSleepingPawnSupport();
	void UpdateClientPose(float DeltaSeconds);
	void TickPose(float DeltaSeconds);

	// 가만히 있는 판자(바닥에서 잠든 판자, 고정된 판자, 보간이 끝난 클라이언트 판자)는 Tick을 끈다.
	// 다시 움직이거나(서버: 위치가 바뀜, 부딪힘) 새 상태를 받으면(클라: OnRep_Material) WakeTick으로 켠다
	bool ShouldKeepTicking() const;
	void WakeTick();
	void OnMeshTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport);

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
	// 마지막 샘플까지 보간을 끝냈는지. 끝났으면 다음 샘플이 올 때까지 위치를 다시 넣지 않는다
	bool bClientBlendDone = false;

	FVector SupportedReachOffset = FVector::ZeroVector;
	FQuat CarryTargetRotation = FQuat::Identity;

#pragma region PhysicsDrag
	// ── 물리 끌기 운반 ──────────────────────────────────────────────
	// 운반(Carried) 중에도 판자는 서버에서 물리 시뮬레이션을 유지한다.
	// 잡은 지점(GrabLocalPoint)만 손 앞 목표 위치로 스프링처럼 당기고,
	// 나머지는 중력·마찰·충돌에 맡겨서 반대쪽 끝이 바닥에 끌리고 벽에 걸리며 따라오게 한다.
	// 클라이언트는 지금처럼 서버가 보내는 위치(RepState)를 보간만 한다.

	// false면 기존 방식(물리 없이 위치를 직접 옮기는 운반)을 쓴다
	UPROPERTY(EditAnywhere, Category = "Material|Drag")
	bool bUsePhysicsDrag = true;

	// 잡은 지점을 목표로 당기는 세기 (오차 1cm당 가속도 cm/s²). 클수록 손에 딱 붙는다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "1.0"))
	float DragStiffness = 100.f;

	// 1이면 출렁임 없이 수렴, 1보다 크면 더 묵직하게 따라온다 (흔들림 감소)
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float DragDampingRatio = 1.3f;

	// 당기는 가속도 상한 (cm/s²). 끼었을 때 판자가 튀어 나가는 것을 막는다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "100.0"))
	float MaxDragAcceleration = 4000.f;

	// 잡은 지점이 목표에서 이 거리(cm) 이상 벌어진 채 DragBreakTime이 지나면 손에서 놓친다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "10.0"))
	float DragBreakDistance = 180.f;

	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float DragBreakTime = 0.6f;

	// 운반 중 감쇠. 각감쇠가 높을수록 빙글빙글 도는 것이 줄어든다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float CarryLinearDamping = 1.f;

	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float CarryAngularDamping = 8.f;

	// 휠로 조절하는 "손 앞 거리"(cm). 새로 잡을 때마다 기본값으로 돌아간다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float DefaultCarryDistance = 100.f;

	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float MinCarryDistance = 60.f;

	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float MaxCarryDistance = 220.f;

	// (물리 끌기 아닐 때만 사용) 우클릭 회전 입력 후 이 시간(초) 동안만 목표 각도로 비틀어 준다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float RotateHoldTime = 0.3f;

	// (물리 끌기 아닐 때만 사용) 회전 스프링 세기
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float RotateStiffness = 60.f;

	// ── 우클릭 기울기 유지 ──
	// 우클릭+마우스로 한 번 기울이면 그 각도(반대쪽 끝의 높이 각도)를 놓을 때까지 유지한다.
	// 무게 때문에 처지는 만큼은 적분(I) 항이 서서히 보정한다.
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float HoldElevationStiffness = 150.f;

	// 처짐 보정 세기. 크게 하면 빨리 원래 각도로 돌아오지만 출렁일 수 있다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float HoldElevationIntegral = 120.f;

	// 기울일 수 있는 최대 각도(도). 위·아래 대칭
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0", ClampMax = "89.0"))
	float MaxHoldElevation = 75.f;

	// 들고 있는 동안 카메라 좌우 회전(yaw)을 따라 판자도 수평으로 돈다. 기울기(pitch)·롤(roll)은 건드리지 않는다
	UPROPERTY(EditAnywhere, Category = "Material|Drag")
	bool bYawFollowsCamera = true;

	// yaw 따라가기 세기 (각도 오차 1rad당 각가속도 rad/s²)
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float YawFollowStiffness = 40.f;

	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (ClampMin = "0.0"))
	float YawFollowDampingRatio = 1.f;

	// ── 단단히 쥐기 (기본) ──
	// 판자 전체 자세를 잡는다: 무게중심을 손 앞으로 당기고(중력 상쇄), 세 축 회전을 목표 자세로 맞춘다.
	// 끄면 예전 방식(잡은 한 점만 당겨 판자가 매달려 흔들림)
	UPROPERTY(EditAnywhere, Category = "Material|Drag")
	bool bRigidCarry = true;

	// 판자 가운데를 손 앞에 둔다 (가까운 끝이 손 앞 거리에 오게). 끄면 잡은 지점을 손 앞에 둔다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry"))
	bool bHoldAtCenter = true;

	// 집을 때 수평으로 든다. 끄면 집은 순간의 기울기를 유지
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry"))
	bool bLevelOnGrab = true;

	// 판자를 손 대신 시점(카메라) 앞에 둔다. 판자가 늘 화면 가운데에 있고, 좌우로 돌면 플레이어를 축으로 돈다
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry"))
	bool bHoldAtViewCenter = true;

	// 좌우로 움직일 때 판자가 관성으로 살짝 돌아가는 최대 각도(도). 0이면 끔
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry", ClampMin = "0.0", ClampMax = "45.0"))
	float CarrySwayYaw = 8.f;

	// 위 각도에 이르는 좌우 속도(cm/s)
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry", ClampMin = "1.0"))
	float CarrySwaySpeedForMax = 450.f;

	// 흔들림이 따라가는 빠르기 (클수록 즉각적)
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry", ClampMin = "0.1"))
	float CarrySwayResponse = 6.f;

	// 목표 자세로 돌리는 세기 (각도 오차 1rad당 각가속도 rad/s²)
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry", ClampMin = "0.0"))
	float RigidRotStiffness = 120.f;

	// 1이면 출렁임 없이 수렴, 크면 더 묵직하게
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry", ClampMin = "0.0"))
	float RigidRotDampingRatio = 1.1f;

	// 회전 각가속도 상한 (rad/s²). 벽에 걸렸을 때 판자가 튀지 않게
	UPROPERTY(EditAnywhere, Category = "Material|Drag", meta = (EditCondition = "bRigidCarry", ClampMin = "1.0"))
	float MaxRigidAngularAcceleration = 60.f;

	void TickRigidCarry(float DeltaSeconds, ACharacter& Leader, const USceneComponent& Hand);
	FVector GetLongLocalAxis() const;

	// 잡은 순간 정한 값들 (서버)
	bool bHasRigidFrame = false;
	float RigidAxisSign = 1.f;
	FQuat RigidRollOffset = FQuat::Identity;

	// 지난 Tick의 목표 위치·시점 yaw (목표가 움직이는 속도를 미리 반영해 플레이어가 돌 때 뒤처지지 않게), 지금 흔들림 각도
	FVector LastRigidTarget = FVector::ZeroVector;
	float LastRigidAimYaw = 0.f;
	float CarrySwayCurrent = 0.f;

	bool IsPhysicsCarry() const;
	// 판자 긴 축의 수평 방향(yaw, 도). 판자가 거의 수직이면 false
	bool GetCarryHeadingYaw(float& OutYawDegrees) const;
	// 판자 긴 축 방향(월드)을 캐릭터 반대쪽을 향하도록 맞춰 돌려준다
	bool GetCarryAwayAxis(const ACharacter& Character, FVector& OutAxis) const;
	void ApplyCarryPhysicsSettings(bool bCarrying);
	void TickPhysicsDrag(float DeltaSeconds);
	void ReleaseFromPhysicsCarry();

	// 현재 손 앞 거리 (서버). 휠 입력으로 AdjustCarryDistance가 바꾼다
	float CarryDistance = 100.f;

	// 잡은 순간의 "판자 yaw - 카메라 yaw". 이 차이를 유지하도록 판자를 돌린다
	float CarryYawOffset = 0.f;
	bool bHasCarryYawOffset = false;

	// 우클릭으로 정한 기울기(도). bHasHeldElevation이면 이 각도를 계속 유지한다
	float HeldElevationDegrees = 0.f;
	bool bHasHeldElevation = false;
	float ElevationErrorIntegral = 0.f;
	// 판자 긴 축(로컬) 중 어느 쪽이 "반대쪽 끝"인지 (+1/-1). 기울이기 시작할 때 정한다
	float HeldAxisSign = 1.f;

	double RotateActiveUntil = 0.0;
	float DragOverstretchTime = 0.f;
	bool bCarryPhysicsApplied = false;
	float SavedLinearDamping = 0.f;
	float SavedAngularDamping = 0.f;
#pragma endregion
};
