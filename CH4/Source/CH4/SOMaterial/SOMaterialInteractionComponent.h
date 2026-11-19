// ============================================================================
// SOMaterialInteractionComponent.h  (캐릭터 쪽 자재 조작)
//
// [통합 작업(integration/2026-11-11)에서 추가·변경된 부분]
//   - TryRequestGrab : 잡기 요청을 실제로 보냈는지 반환 (E 한 키로 잡기/접합을 고르기 위함)
//   - RequestAdjustCarryDistance / Server_AdjustCarryDistance : 마우스 휠 거리 조절
//   - NotifyMaterialJoined : 본드건·네일건으로 고정됐을 때 운반·지지 상태 정리
//   - JoinAutoCompleteTimer : 접합 게이지가 차면 서버가 자동 완료
//   - JoinAimTolerance / JoinAimNormalDotMin : 접합 시작 판정 완화
//
// [연결된 곳]
//   - ASOPlayerCharacter  : E(잡기·놓기·해체), 좌클릭 길게(받치기), 우클릭(기울기·Q/E 돌리기), 휠(거리) 입력을 이 컴포넌트로 보냄
//   - ASOMaterial         : 서버에서 실제 상태 변경
//   - ASOMaterial         : 고정(TryCommitFoamJoint) 시 NotifyMaterialJoined 호출
//   - USOHUDWidget        : 운반·지지·접합 상태를 읽어 안내 표시
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "SOMaterialInteractionComponent.generated.h"

class ASOMaterial;
class ACharacter;
class UPrimitiveComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSupportChanged, bool, bIsSupporting);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSupportReachWarningChanged, bool, bWarningActive);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSupportResumeBlockedByRider);

class ASOPickupItem;
class ASOBackpack;
class APlayerState;
class USOInventoryComponent;
class ACharacter;

UENUM(BlueprintType)
enum class EJoinRejectReason : uint8
{
	None,
	NoTarget,       // 근처에 지지 중인 판자가 없음
	Busy,           // 이미 접합 중이거나 판자를 들고 있음
	NotSupported,   // 판자가 Supported가 아님
	InvalidItem,    // 접합 재료가 아님 / 쓸 수 없는 인벤토리
	NotEnough,      // 개수나 남은 양이 부족함
	NoSurface,      // 판자 끝 주변에 붙일 면이 없음
	SlotBusy,       // 슬롯이 다른 작업으로 잠겨 있음
	TooEarly,       // 홀드 시간이 다 차기 전에 완료 요청
	Interrupted,    // 작업 도중 조건이 깨짐
	HasRider        // 판자 위에 사람이 있어 해체할 수 없음
};

USTRUCT(BlueprintType)
struct FSOJoinProgress
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	float HoldTime = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Joint")
	double StartServerTime = 0.0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnJoinRejected, EJoinRejectReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnJoinProgressChanged);

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOMaterialInteractionComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	USOMaterialInteractionComponent();
	
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestGrab();

	// 잡기 요청을 서버에 보냈으면 true (조준한 곳에 잡을 판자가 없으면 false)
	UFUNCTION(BlueprintCallable, Category = "Material")
	bool TryRequestGrab();

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestRelease();

	void ForceRelease();

	UFUNCTION(BlueprintPure, Category = "Material")
	ASOMaterial* GetCarriedMaterial() const { return CarriedMaterial; }

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestToggleSupport();

	// 좌클릭 길게: true = 들고 있는 판자를 그 자리에 받치기, false = 받치기를 끝내고 다시 들기
	// (위에 사람이 있거나 고정됐으면 다시 들지 않고 손만 놓는다)
	void RequestSetSupportHeld(bool bHeld);

	// 지지(손으로 잡기)를 풀고 판자를 놓는다. 고정점이 없으면 판자는 물리로 떨어진다
	// (E를 누를 때, 스태미나가 다 떨어졌을 때 SOPlayerCharacter가 호출)
	UFUNCTION(BlueprintCallable, Category = "Material|Support")
	void RequestReleaseSupport();

	UFUNCTION(BlueprintCallable, Category = "Material|Carry")
	bool HandleCarryLookInput(float MouseX, float MouseY, bool bRotateKeyDown);

	// (소유 클라이언트) 들고 있는 판자를 좌우로 돌린다(도). 모아서 30Hz로 서버에 보낸다
	void AddCarryYawInput(float YawDegrees);

	// 마우스 휠: 들고 있는 판자를 손 앞에서 DeltaCm만큼 멀리(+)/가까이(-). 들고 있지 않으면 무시
	UFUNCTION(BlueprintCallable, Category = "Material|Carry")
	void RequestAdjustCarryDistance(float DeltaCm);

	// (서버) 내가 들고 있거나 지지하던 판자가 본드건·네일건으로 고정되었을 때 손을 정리한다.
	// ASOMaterial::TryCommitFoamJoint가 직접 호출한다
	void NotifyMaterialJoined(ASOMaterial* Material);

	// (서버) 파도에 맞아 들고 있거나 받치고 있던 판자를 손에서 놓친다
	void DropForWave(ASOMaterial* Material);

	UFUNCTION(BlueprintPure, Category = "Material")
	ASOMaterial* GetSupportedMaterial() const { return SupportedMaterial; }

	UFUNCTION(BlueprintPure, Category = "Material")
	bool IsSupporting() const { return SupportedMaterial != nullptr; }

	UPROPERTY(BlueprintAssignable, Category = "Material")
	FOnSupportChanged OnSupportChanged;

	UPROPERTY(BlueprintAssignable, Category = "Material|Support")
	FOnSupportResumeBlockedByRider OnSupportResumeBlockedByRider;

	UPROPERTY(BlueprintAssignable, Category = "Material|Support")
	FOnSupportReachWarningChanged OnSupportReachWarningChanged;

	UFUNCTION(BlueprintPure, Category = "Material|Support")
	bool IsSupportReachWarningActive() const { return bSupportReachWarning; }

	UFUNCTION(BlueprintCallable, Category = "Joint")
	void RequestBeginJoin(USOInventoryComponent* Inventory, int32 SlotIndex);

	UFUNCTION(BlueprintCallable, Category = "Joint")
	void RequestBeginJoinAuto();

	UFUNCTION(BlueprintCallable, Category = "Joint")
	void RequestCompleteJoin();

	UFUNCTION(BlueprintCallable, Category = "Joint")
	void RequestCancelJoin();

	UFUNCTION(BlueprintPure, Category = "Joint")
	bool IsJoining() const { return JoinProgress.HoldTime > 0.f; }

	UFUNCTION(BlueprintPure, Category = "Joint")
	float GetJoinProgress() const ;

	UPROPERTY(BlueprintAssignable, Category = "Joint")
	FOnJoinRejected OnJoinRejected;

	UPROPERTY(BlueprintAssignable, Category = "Joint")
	FOnJoinProgressChanged OnJoinProgressChanged;

	// ── 해체 (E 길게) ──
	// 화면 중앙에 조준한, 손 닿는 거리 안의 고정된 판자 (로컬). 없으면 nullptr. HUD 안내에도 쓴다
	ASOMaterial* FindDismantleTarget() const;

	// E를 누를 때: 조준한 고정 판자의 해체를 시작한다 (로컬). 서버로 요청을 보냈으면 true
	bool TryRequestBeginDismantle();

	// E를 뗄 때: 아직 진행 중이면 취소 (로컬)
	void RequestCancelDismantle();

	UFUNCTION(BlueprintPure, Category = "Material|Dismantle")
	bool IsDismantling() const { return DismantleProgress.HoldTime > 0.f; }

	UFUNCTION(BlueprintPure, Category = "Material|Dismantle")
	float GetDismantleProgress() const;

	// 진행 중인 해체가 끝나면 판자가 부서지는지 (소유자 HUD 안내용)
	UFUNCTION(BlueprintPure, Category = "Material|Dismantle")
	bool IsDismantleBreaking() const { return bDismantleWillBreak; }

	// 진행 중인 해체로 같이 떨어질, 이 판자에 매달린 판자 수 (소유자 HUD 안내용)
	UFUNCTION(BlueprintPure, Category = "Material|Dismantle")
	int32 GetDismantleCollapseCount() const { return DismantleCollapseCount; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION(Server, Reliable)
	void Server_Grab(ASOMaterial* Material, FVector_NetQuantize10 RequestedLocalPoint);

	UFUNCTION(Server, Reliable)
	void Server_Release();

	void TryGrab(ASOMaterial* Material, const FVector* RequestedLocalPoint = nullptr);
	void ReleaseCarried(bool bForced);

	UFUNCTION(Server, Reliable)
	void Server_ToggleSupport();

	UFUNCTION(Server, Reliable)
	void Server_SetSupportHeld(bool bHeld);

	UFUNCTION(Server, Reliable)
	void Server_ReleaseSupport();

	UFUNCTION(Server, Reliable)
	void Server_RotateCarry(ASOMaterial* Material, float YawDegrees, float PitchDegrees);

	UFUNCTION(Server, Reliable)
	void Server_AdjustCarryDistance(ASOMaterial* Material, float DeltaCm);

	void FlushCarryLookInput();

	FVector2D PendingCarryLook = FVector2D::ZeroVector;
	TWeakObjectPtr<ASOMaterial> PendingCarryLookMaterial;
	FTimerHandle CarryLookTimer;

	void TryResumeFromSupport();

	void BeginSupport();
	void EndSupport();
	void CheckSupportMove();
	void NotifySupportChanged();

	bool IsGrabPointInRange(const ACharacter& Character, const FVector& Point) const;
	bool TraceGrabSurface(const FVector& Start, const FVector& End, FHitResult& OutHit) const;

	UFUNCTION(Client, Reliable)
	void Client_SupportResumeBlockedByRider();

	UFUNCTION()
	void OnRep_SupportReachWarning();

	void SetSupportReachWarning(bool bNewWarning);

	UFUNCTION()
	void OnRep_SupportedMaterial();

	ACharacter* GetOwnerCharacter() const;

	UPROPERTY(Replicated)
	TObjectPtr<ASOMaterial> CarriedMaterial;
		
	UPROPERTY(EditDefaultsOnly, Category = "Material")
	float MaxGrabDistance = 250.f;

	UPROPERTY(ReplicatedUsing = OnRep_SupportedMaterial)
	TObjectPtr<ASOMaterial> SupportedMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "Material")
	float MaxSupportMoveDistance = 100.f;

	UPROPERTY(EditDefaultsOnly, Category = "Material")
	float SupportCheckInterval = 0.25f;

	UPROPERTY(ReplicatedUsing = OnRep_SupportReachWarning)
	bool bSupportReachWarning = false;
	
	UPROPERTY(EditDefaultsOnly, Category = "Material|Support", meta = (ClampMin = "0.05", ClampMax = "0.99"))
	float SupportReachWarningRatio = 0.80f;

	FTimerHandle SupportCheckTimer;

private:
	UFUNCTION(Server, Reliable)
	void Server_BeginJoin(ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex, UPrimitiveComponent* Surface, FVector AimPoint, FVector AimNormal);

	UFUNCTION(Server, Reliable)
	void Server_CompleteJoin();

	UFUNCTION(Server, Reliable)
	void Server_CancelJoin();

	UFUNCTION(Client, Reliable)
	void Client_JoinRejected(EJoinRejectReason Reason);

	void BeginJoin(ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex, UPrimitiveComponent* Surface, const FVector& AimPoint, const FVector& AimNormal);
	bool IsActiveJoinContactValid() const;
	void CheckActiveJoinContact();
	void CompleteJoin();
	void CancelJoin();
	void ClearJoin();
	void RejectJoin(EJoinRejectReason Reason);
	void NotifyJoinProgressChanged();

	ASOMaterial* FindJoinTarget() const;
	int32 FindJoinEnd(ASOMaterial* Material) const;
	bool FindJointItemSlot(USOInventoryComponent*& OutInventory, int32& OutSlotIndex) const;
	USOInventoryComponent* GetOwnerInventory() const;
	APlayerState* GetOwnerPlayerState() const;

	UFUNCTION()
	void OnRep_JoinProgress();

	//Server
	UPROPERTY(ReplicatedUsing = OnRep_JoinProgress)
	FSOJoinProgress JoinProgress;

	UPROPERTY(EditDefaultsOnly, Category = "Joint")
	float MaxJoinDistance = 250.f;

	// 접합 시작 시 클라이언트 조준 지점과 서버 재확인 지점의 허용 오차(cm). 이전 12
	UPROPERTY(EditDefaultsOnly, Category = "Joint")
	float JoinAimTolerance = 30.f;

	// 클라이언트·서버가 본 면 방향이 이 값 이상 비슷하면 같은 면으로 인정 (0.7 ≈ 45도). 이전 0.98
	UPROPERTY(EditDefaultsOnly, Category = "Joint")
	float JoinAimNormalDotMin = 0.7f;

	UPROPERTY(EditDefaultsOnly, Category = "Joint")
	float JoinTimeTolerance = 0.1f;

	TWeakObjectPtr<ASOMaterial> JoinMaterial;
	TWeakObjectPtr<UPrimitiveComponent> JoinSurface;
	FVector JoinFacePoint = FVector::ZeroVector;
	FVector JoinFaceNormal = FVector::ZeroVector;
	FTimerHandle JoinContactTimer;

	// 홀드 시간이 지나면 CompleteJoin을 자동 호출 (서버)
	FTimerHandle JoinAutoCompleteTimer;
	TWeakObjectPtr<USOInventoryComponent> JoinInventory;
	int32 JoinSlotIndex = INDEX_NONE;
	int32 JoinEndIndex = INDEX_NONE;
	double JoinStartTime = 0.0;

	bool bLocalJoinRequested = false;

	// ── 해체 ──
	UFUNCTION(Server, Reliable)
	void Server_BeginDismantle(ASOMaterial* Material);

	UFUNCTION(Server, Reliable)
	void Server_CancelDismantle();

	// 서버: 거리·조준·위에 사람 여부를 다시 확인한다
	bool IsDismantleStillValid(const ASOMaterial* Material) const;
	void CheckDismantle();
	void CompleteDismantle();
	void ClearDismantle();

	// E를 이만큼(초) 누르고 있어야 해체된다
	UPROPERTY(EditDefaultsOnly, Category = "Material|Dismantle", meta = (ClampMin = "0.1"))
	float DismantleHoldTime = 2.f;

	// 해체 진행도 (소유자에게만 복제. 접합 게이지와 같은 구조)
	UPROPERTY(Replicated)
	FSOJoinProgress DismantleProgress;

	UPROPERTY(Replicated)
	bool bDismantleWillBreak = false;

	UPROPERTY(Replicated)
	uint8 DismantleCollapseCount = 0;

	// 서버: 이 판자를 해체하면 같이 떨어질 판자 수 (판자 위 사람은 막지 않고 같이 떨어진다)
	uint8 ComputeDismantleCollapseCount(const ASOMaterial* Material) const;

	TWeakObjectPtr<ASOMaterial> DismantleMaterial;
	FTimerHandle DismantleCompleteTimer;
	FTimerHandle DismantleCheckTimer;
};
