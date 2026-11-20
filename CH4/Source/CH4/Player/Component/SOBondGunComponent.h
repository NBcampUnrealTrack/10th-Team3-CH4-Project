// ============================================================================
// SOBondGunComponent.h
//
// [역할]
//   본드건(폼건). 본드 아이템을 손에 들고 좌클릭으로 폼을 뿌려 판자를 벽·바닥에 고정한다.
//
// [연결된 곳]
//   - ASOPlayerCharacter    : 이 컴포넌트를 생성(BondGunComp), 슬롯 키 / 좌클릭 입력을 넘겨줌
//   - USOInventoryComponent : 장착할 슬롯 확인, 폼 한 방울마다 본드 남은 양 차감(ConsumeRemainingAmount)
//   - ASOMaterial           : 고정 판정 후 TryCommitFoamJoint()로 판자 고정
//   - USOMaterialInteractionComponent : 판자를 지지 중이던 플레이어의 지지 상태 정리
//   - USOHUDWidget          : IsEquipped / GetSprayProgress / HasSprayTarget을 읽어 게이지·안내 표시
//
// [네트워크]
//   - 장착·분사·판정은 전부 서버. 클라이언트는 Request*()로 요청만 보낸다.
//   - Deposits(폼 방울 목록)는 모두에게 복제 → 각자 화면에 그린다.
//   - SprayProgress / Debug* 값은 소유 클라이언트에게만 복제 (HUD·디버그 표시용).
//
// [에디터에서 조절]
//   BP_SOPlayerCharacter > BondGunComponent > BondGun|Spray, BondGun|Join, BondGun|Visual
//
// [아직 안 된 것]
//   폼 이펙트 에셋(지금은 디버그 점/선), 판자끼리 고정
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "SOBondGunComponent.generated.h"

class ACharacter;
class ASOMaterial;
class UPrimitiveComponent;
class UStaticMesh;
class UStaticMeshComponent;
class USOInventoryComponent;
class UWorld;
class UMaterialInterface;

// 표면에 묻은 본드 한 방울. 붙은 컴포넌트 기준 위치라서 판자가 움직이면 같이 따라간다
USTRUCT()
struct FSOBondDeposit
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UPrimitiveComponent> AttachedTo = nullptr;

	UPROPERTY()
	FVector_NetQuantize10 LocalPosition = FVector::ZeroVector;

	// 맞은 면의 바깥 방향 (붙은 컴포넌트 기준). 폼 방울 메시를 표면에 맞춰 세울 때 쓴다
	UPROPERTY()
	FVector_NetQuantizeNormal LocalNormal = FVector::UpVector;
};

/**
 * 본드건 (폼건 방식).
 *
 * 흐름
 *  1) 키 2로 본드건을 손에 든다 (SOPlayerCharacter의 손 슬롯). 다른 손 슬롯을 고르면 내려놓는다.
 *     본드건은 탄창(Magazine)을 가진다. 탄창이 비면 본드 아이템을 4·5 슬롯으로 들고 좌클릭해 충전한다
 *     (RequestRefillFromSlot). 탄창이 찰 때까지만 아이템에서 빼고, 남은 양은 아이템에 그대로 남는다.
 *  2) 본드건을 든 상태에서 좌클릭을 누르고 있으면 화면 중앙으로 본드가 일정 간격으로 뿌려지고,
 *     맞은 표면(벽·땅·판자)에 본드 방울(Deposit)이 묻는다. 한 방울마다 탄창을 BondPerDeposit만큼 쓴다.
 *  3) (프레이 GLOO 건처럼) 방울이 떨어진 지점 주변(JoinBondRadius)에
 *     "판자에 묻은 폼"과 "벽·바닥에 묻은 폼"이 각각 MinDepositsPerSide개 이상, 합쳐서 RequiredDepositsForJoin개 이상이고,
 *     그 근처에서 판자와 표면 사이가 MaxFoamGap 이하로 가까우면, 판자가 그 지점에서 그 표면에 고정된다.
 *     판자 끝이 아니어도 된다. 여러 플레이어가 뿌린 폼도 함께 센다.
 *
 * 판정·방울 생성은 서버가 하고, 방울 목록은 모든 클라이언트에 복제한다(지금은 디버그 점으로 표시).
 * 판자끼리 접합은 다음 단계에서 다룬다.
 */
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class CH4_API USOBondGunComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USOBondGunComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// 손에 들기/내려놓기 (로컬). 손 슬롯이 본드건으로 바뀔 때 SOPlayerCharacter가 호출한다
	UFUNCTION(BlueprintCallable, Category = "BondGun")
	void RequestSetEquipped(bool bNewEquipped);

	// 인벤토리 SlotIndex의 본드 아이템으로 탄창 충전 (로컬). 탄창이 찰 때까지만 뺀다
	UFUNCTION(BlueprintCallable, Category = "BondGun")
	void RequestRefillFromSlot(int32 SlotIndex);

	// 탄창 잔량 / 최대치 (모두에게 복제)
	UFUNCTION(BlueprintPure, Category = "BondGun")
	int32 GetMagazine() const { return Magazine; }

	UFUNCTION(BlueprintPure, Category = "BondGun")
	int32 GetMagazineCapacity() const { return MagazineCapacity; }

	// 좌클릭 누름/뗌 (로컬)
	UFUNCTION(BlueprintCallable, Category = "BondGun")
	void RequestSpray(bool bPressed);

	UFUNCTION(BlueprintPure, Category = "BondGun")
	bool IsEquipped() const { return bEquipped; }

	// (서버) 모든 플레이어의 본드 방울 중 Component에 묻은 것을 지운다. 판자를 해체할 때 사용
	static void RemoveDepositsOn(UWorld* World, const UPrimitiveComponent* Component);

	UFUNCTION(BlueprintPure, Category = "BondGun")
	bool IsSpraying() const { return bSpraying; }

	// 지금 뿌리는 이음새의 접합 진행도 0~1 (묻은 방울 수 기준). 소유 클라이언트에서만 의미 있음
	UFUNCTION(BlueprintPure, Category = "BondGun")
	float GetSprayProgress() const { return SprayProgress; }

	// 지금 뿌리는 곳 근처에 접합할 판자 끝이 있는지. 소유 클라이언트에서만 의미 있음
	UFUNCTION(BlueprintPure, Category = "BondGun")
	bool HasSprayTarget() const { return bHasSprayTarget; }

	// (서버) 강제 해제. 판자를 잡을 때 등
	void ForceUnequip();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ── 분사 ──
	// 분사 사거리(cm)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray")
	float SprayRange = 300.f;

	// 방울이 나가는 간격(초). 0.08이면 초당 약 12방울
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray", meta = (ClampMin = "0.01"))
	float SprayInterval = 0.08f;

	// 분사 퍼짐 각도(도). 클수록 넓게 흩뿌려진다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray", meta = (ClampMin = "0.0"))
	float SpraySpreadDegrees = 2.5f;

	// 한 방울당 쓰는 탄창 양
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray", meta = (ClampMin = "0"))
	int32 BondPerDeposit = 1;

	// ── 탄창 ──
	// 탄창 최대치. 방울 하나가 BondPerDeposit만큼 쓰므로 100이면 약 100방울 (= 접합 8번 정도)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Magazine", meta = (ClampMin = "1"))
	int32 MagazineCapacity = 100;

	// 시작할 때 탄창에 들어 있는 양. 0이면 본드 아이템으로 충전해야 쓸 수 있다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Magazine", meta = (ClampMin = "0"))
	int32 StartingMagazine = 0;

	// 탄창에 아무것도 충전하지 않았을 때 접합 내구도에 쓸 기본값 (충전하면 그 아이템의 DT_Item 값을 쓴다)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Magazine", meta = (ClampMin = "0.1"))
	float DefaultJointMaxDurability = 60.f;

	// 플레이어 한 명이 남길 수 있는 방울 수. 넘으면 오래된 것부터 지운다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray", meta = (ClampMin = "10"))
	int32 MaxDeposits = 300;

	// ── 접합 판정 (판자 어디든 ↔ 벽·바닥) ──
	// 방울이 떨어진 지점에서 이 거리(cm) 안의 폼만 센다 = 폼 덩어리 크기
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Join", meta = (ClampMin = "1.0"))
	float JoinBondRadius = 40.f;

	// 판자 쪽, 벽·바닥 쪽 각각 최소 방울 수 (양쪽에 다 묻어야 이어진다)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Join", meta = (ClampMin = "1"))
	int32 MinDepositsPerSide = 3;

	// 양쪽 합쳐서 필요한 방울 수
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Join", meta = (ClampMin = "1"))
	int32 RequiredDepositsForJoin = 12;

	// 폼이 메울 수 있는 판자-표면 사이 최대 틈(cm). 이보다 떨어져 있으면 폼이 있어도 안 붙는다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Join", meta = (ClampMin = "0.0"))
	float MaxFoamGap = 25.f;

	// ── 표시 ──
	// 본드건을 붙일 캐릭터 메시 소켓. 비워 두거나 없으면 GrabPoint(가슴 앞, 캐릭터 정면 기준)에 붙인다.
	// 손 뼈 방향은 캐릭터마다 달라서 기본값은 GrabPoint를 쓴다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Visual")
	FName HandSocketName = NAME_None;

	// 본드건 모양 (기본: /Game/Stick_On/Tools/BondGun/SM_BondGun, 없으면 엔진 원통)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Visual")
	TObjectPtr<UStaticMesh> GunMesh;

	// SM_BondGun 기준: 노즐이 -X라 180도 돌리고, 59cm → 약 35cm(0.6), 손잡이가 GrabPoint 앞 오른쪽에 오게 둔다.
	// [임시] 지금은 GrabPoint(얼굴 높이) 기준이라 입 앞에 보인다. 총 드는 애니메이션이 들어오면
	// HandSocketName에 손 소켓을 넣고 이 값을 그 소켓 기준으로 다시 맞춘다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Visual")
	FTransform GunRelativeTransform = FTransform(FRotator(0.0, 180.0, 0.0), FVector(41.6, 18.0, -2.0), FVector(0.6));

	// 폼 거품 하나의 모양 (기본: 엔진 구, 지름 100cm 기준으로 줄여 씀). 인스턴스로 그린다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Visual")
	TObjectPtr<UStaticMesh> FoamMesh;

	// 기본: /Game/Stick_On/Tools/BondGun/M_BondFoam
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Visual")
	TObjectPtr<UMaterialInterface> FoamMaterial;

	// ── 폼 부풀기 ──
	// 방울 하나 = 작은 거품 여러 개. 맞은 지점 가운데에서 하나씩 차례로 올라와 바깥으로 퍼지며 부푼다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Foam", meta = (ClampMin = "1", ClampMax = "16"))
	int32 FoamBubblesPerDeposit = 6;

	// 거품 하나의 지름 범위(cm)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Foam")
	FVector2D FoamBubbleSize = FVector2D(3.5, 7.5);

	// 거품이 가운데에서 퍼져 나가는 최대 거리(cm)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Foam", meta = (ClampMin = "0.0"))
	float FoamBubbleSpread = 5.f;

	// 표면 방향으로 눌린 정도 (1 = 둥근 구, 0.6 = 납작한 거품)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Foam", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float FoamBubbleSquash = 0.7f;

	// 거품 하나가 다 부푸는 데 걸리는 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Foam", meta = (ClampMin = "0.05"))
	float FoamGrowTime = 0.4f;

	// 첫 거품과 마지막 거품이 올라오는 시간 차(초). 클수록 보글보글 차례로 올라온다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Foam", meta = (ClampMin = "0.0"))
	float FoamBubbleStagger = 0.35f;

	// 부푸는 동안 크기가 떨리는 정도 (보글거림). 0이면 떨림 없음
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Foam", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float FoamFizz = 0.12f;

	// 본드 자국 에셋이 생기기 전까지: 방울은 디버그 점, 분사 줄기는 디버그 선으로 그린다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Visual")
	bool bDrawDebugBond = false;

	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Visual", meta = (ClampMin = "1.0"))
	float DebugDepositSize = 12.f;

	// ── 분사 줄기 (표시 전용, 모든 화면) ──
	// 뿌리는 동안 노즐에서 폼 덩어리가 날아가고, 닿은 곳에서 퍼지며 사라진다. 허공에 뿌리면 포물선으로 떨어진다
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray Visual", meta = (ClampMin = "0.0"))
	float SprayBlobsPerSecond = 40.f;

	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray Visual", meta = (ClampMin = "1.0"))
	float SprayBlobSpeed = 1100.f;

	// 덩어리 지름 범위(cm)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray Visual")
	FVector2D SprayBlobSize = FVector2D(2.5f, 4.5f);

	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray Visual", meta = (ClampMin = "0.0"))
	float SprayBlobGravityScale = 0.6f;

	// 아무 데도 안 닿으면 이 시간(초) 뒤 사라짐
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray Visual", meta = (ClampMin = "0.1"))
	float SprayBlobLifeTime = 1.2f;

	// 닿은 뒤 퍼지며 사라지는 시간(초)
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray Visual", meta = (ClampMin = "0.05"))
	float SprayBlobSplatTime = 0.35f;

	// 덩어리가 퍼지는 각도(도). 실제 방울보다 조금 넓게
	UPROPERTY(EditDefaultsOnly, Category = "BondGun|Spray Visual", meta = (ClampMin = "0.0"))
	float SprayBlobSpreadDegrees = 4.f;

private:
	struct FSprayBlob
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector SplatNormal = FVector::UpVector;
		float Age = 0.f;
		float Size = 3.f;
		float SplatAge = -1.f; // 0 이상이면 닿아서 퍼지는 중
	};

	// 분사 줄기 덩어리 갱신·그리기 (데디케이티드 서버 제외)
	void UpdateSprayBlobs(float DeltaTime);

	TArray<FSprayBlob> SprayBlobs;
	float SprayBlobAccumulator = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> SprayBlobInstances;

	UFUNCTION(Server, Reliable)
	void Server_SetEquipped(bool bNewEquipped);

	UFUNCTION(Server, Reliable)
	void Server_RefillFromSlot(int32 SlotIndex);

	UFUNCTION(Server, Reliable)
	void Server_SetSpraying(bool bNewSpraying);

	UFUNCTION()
	void OnRep_Equipped();

	void RefreshGunVisual();
	void ResetSprayState();

	// 서버: 분사 간격마다 방울을 하나 쏴서 묻히고, 접합 조건을 검사한다
	void ServerTickSpray(float DeltaTime);
	bool EmitDeposit(FVector& OutHitPoint);
	void EvaluateJoins(const FVector* SprayPoint);
	void RemoveInvalidDeposits();

	bool GetSprayView(FVector& OutLocation, FRotator& OutRotation) const;
	void DrawBondDebug() const;

	ACharacter* GetOwnerCharacter() const;
	USOInventoryComponent* GetOwnerInventory() const;

	// ── 디버그: 지금 작업 중인 이음새 상태 (소유 클라이언트에 복제해서 화면에 표시) ──
	// 0 근처 판자 없음 / 1 판자 쪽 부족 / 2 벽 쪽 부족 / 3 방울 더 필요 / 4 벽이 Static이 아님 / 5 판자-벽 틈이 넓음 / 6 고정됨
	UPROPERTY(Replicated)
	uint8 DebugJoinStatus = 0;

	UPROPERTY(Replicated)
	FVector_NetQuantize10 DebugTargetEnd = FVector::ZeroVector;

	UPROPERTY(Replicated)
	uint8 DebugPlankCount = 0;

	UPROPERTY(Replicated)
	uint8 DebugSurfaceCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Equipped)
	bool bEquipped = false;

	// 탄창 잔량 (서버가 관리, 모두에게 복제)
	UPROPERTY(Replicated)
	int32 Magazine = 0;

	// 마지막으로 충전한 본드 아이템 ID. 접합 내구도를 DT_Item에서 찾을 때 쓴다 (서버 전용)
	FName LoadedItemID = NAME_None;

	UPROPERTY(Replicated)
	bool bSpraying = false;

	UPROPERTY(Replicated)
	float SprayProgress = 0.f;

	UPROPERTY(Replicated)
	bool bHasSprayTarget = false;

	// 이 플레이어가 뿌린 본드 방울. 모두에게 복제 (표시용, 접합 판정은 서버)
	UPROPERTY(Replicated)
	TArray<FSOBondDeposit> Deposits;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> GunMeshComponent;

	// 폼 방울 표시 (클라이언트·리슨 서버. 월드 좌표 인스턴스)
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> FoamInstances;

	// 지난번에 그린 방울 수. 바뀌었거나, 부푸는 중이거나, 움직이는 물체에 묻은 방울이 있으면 다시 그린다
	int32 LastFoamCount = INDEX_NONE;
	bool bFoamWasGrowing = false;

	// 방울이 묻은 움직일 수 있는 물체들의 위치 해시. 바뀌면(물체가 움직이면) 다시 그린다
	uint32 LastFoamMoveHash = 0;

	// 이 화면에서 방울을 처음 본 시각 (방울 키 → 월드 시간). 부풀기 애니메이션의 시작점
	TMap<uint32, double> FoamBirthTimes;

	void UpdateFoamVisuals();
	static uint32 GetDepositKey(const FSOBondDeposit& Deposit);

	float SprayAccumulator = 0.f;
	// 분사 줄기 표시용 (서버에서 마지막으로 맞은 지점)
	FVector LastSprayPoint = FVector::ZeroVector;
};
