// ============================================================================
// SONailGunComponent.h
//
// [역할]
//   네일건 (키 3). 좌클릭 한 번에 못 한 발. 판자를 맞히면 못이 판자를 뚫고 바로 뒤의 벽·바닥에 박혀
//   판자를 그 자리에 즉시 고정한다. 못 고정은 내구도가 없다 (부서지지 않음. 해체 기능은 다음 작업)
//
// [흐름]
//   1) 키 3으로 손에 든다 (SOPlayerCharacter의 손 슬롯). 다른 손 슬롯을 고르면 내려놓는다.
//   2) 탄창(Magazine) = 못 개수. 비면 못 아이템을 4·5로 들고 좌클릭해 충전 (RequestRefillFromSlot).
//      탄창이 찰 때까지만 아이템에서 빼고 남은 개수는 아이템에 그대로 둔다.
//   3) 좌클릭 → 서버가 화면 중앙으로 한 발 쏜다 (쏠 때마다 못 1개 소모).
//      처음 맞은 것이 접합 가능한 판자이고, 맞은 지점에서 NailLength 안쪽에 정적인 벽·바닥이 있으면 고정.
//      팀원이 들고 대고 있는 판자도 고정된다 (고정 순간 그 사람 손에서 빠짐)
//
// [못 아이템 구분]
//   DT_Item에서 bIsJointItem = true 이고 bConsumeRemaining = false 인 아이템 (개수로 쓰는 접합 아이템).
//   bConsumeRemaining = true 인 접합 아이템은 본드(본드건 충전용)
//
// [연결된 곳]
//   - ASOPlayerCharacter : 손 슬롯 3에서 RequestSetEquipped / RequestFire, 4·5로 든 못 아이템 사용 시 RequestRefillFromSlot
//   - ASOMaterial        : CanAcceptJoint / CanJoinToSurface / TryCommitFoamJoint (본드건과 같은 접합 경로)
//   - USOHUDWidget       : IsEquipped / GetMagazine / GetMagazineCapacity로 안내 문구 표시
//
// [에디터에서 조절]
//   BP_SOPlayerCharacter > NailGunComponent > NailGun|Fire, NailGun|Magazine, NailGun|Visual
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SONailGunComponent.generated.h"

class ACharacter;
class ASOMaterial;
class UStaticMesh;
class UStaticMeshComponent;
class USOInventoryComponent;

// 마지막 발사 결과 (소유자 화면 안내용)
UENUM(BlueprintType)
enum class ESONailShotResult : uint8
{
	None,
	Nailed,			// 판자가 고정됨
	NoPlank,		// 판자를 맞히지 못함
	PlankFixed,		// 이미 양쪽이 고정된 판자 등, 더 고정할 수 없는 판자
	NoSurface,		// 판자 뒤 가까이에 벽·바닥이 없음
	BadSurface,		// 뒤에 있는 것이 움직이는 물체·판자 등 고정할 수 없는 것
};

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class CH4_API USONailGunComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USONailGunComponent();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// 손에 들기/내려놓기 (로컬). 손 슬롯이 네일건으로 바뀔 때 SOPlayerCharacter가 호출한다
	UFUNCTION(BlueprintCallable, Category = "NailGun")
	void RequestSetEquipped(bool bNewEquipped);

	// 좌클릭 한 번 (로컬)
	UFUNCTION(BlueprintCallable, Category = "NailGun")
	void RequestFire();

	// 인벤토리 SlotIndex의 못 아이템으로 탄창 충전 (로컬). 탄창이 찰 때까지만 뺀다
	UFUNCTION(BlueprintCallable, Category = "NailGun")
	void RequestRefillFromSlot(int32 SlotIndex);

	UFUNCTION(BlueprintPure, Category = "NailGun")
	bool IsEquipped() const { return bEquipped; }

	UFUNCTION(BlueprintPure, Category = "NailGun")
	int32 GetMagazine() const { return Magazine; }

	UFUNCTION(BlueprintPure, Category = "NailGun")
	int32 GetMagazineCapacity() const { return MagazineCapacity; }

	// 소유자에게만 정확하다 (Client RPC로 받음)
	UFUNCTION(BlueprintPure, Category = "NailGun")
	ESONailShotResult GetLastShotResult() const { return LastShotResult; }

	// 마지막 결과를 받은 시각 (소유 클라이언트의 월드 시간). HUD가 잠깐만 보여 줄 때 쓴다
	UFUNCTION(BlueprintPure, Category = "NailGun")
	double GetLastShotTime() const { return LastShotClientTime; }

	// 내려놓기 (서버)
	void ForceUnequip();

	// 이 아이템이 못(네일건 충전용)인지
	static bool IsNailItem(const struct FSOItemData* ItemData);

protected:
	// ── 발사 ──
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Fire", meta = (ClampMin = "50.0"))
	float FireRange = 500.f;

	// 연사 간격(초). 서버가 이보다 빠른 요청은 무시한다
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Fire", meta = (ClampMin = "0.05"))
	float FireInterval = 0.3f;

	// 못 길이(cm): 판자를 맞힌 지점에서 이 거리 안에 벽·바닥이 있어야 고정된다 (판자 두께 + 틈)
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Fire", meta = (ClampMin = "1.0"))
	float NailLength = 30.f;

	// ── 탄창 ──
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Magazine", meta = (ClampMin = "1"))
	int32 MagazineCapacity = 20;

	// 시작할 때 들어 있는 못 개수. 0이면 못 아이템으로 충전해야 쏠 수 있다
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Magazine", meta = (ClampMin = "0"))
	int32 StartingMagazine = 0;

	// 아무것도 충전하지 않았을 때 접합 기록에 남길 아이템 ID
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Magazine")
	FName DefaultNailItemID = TEXT("Nail");

	// ── 표시 ──
	// 비워 두거나 없으면 GrabPoint(가슴 앞, 캐릭터 정면 기준)에 붙인다 (본드건과 같음)
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Visual")
	FName HandSocketName = NAME_None;

	// 네일건 모양 (기본: /Game/Stick_On/Tools/NailGun/SM_NailGun, 없으면 엔진 상자)
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Visual")
	TObjectPtr<UStaticMesh> GunMesh;

	// SM_NailGun 기준: 총구가 +Y라 -90도 돌리고, 원본이 커서(길이 453) 약 30cm로 0.066, 손잡이가 GrabPoint 앞 오른쪽에 오게 둔다.
	// [임시] 본드건과 같이, 총 드는 애니메이션이 들어오면 손 소켓 기준으로 다시 맞춘다
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Visual")
	FTransform GunRelativeTransform = FTransform(FRotator(0.0, -90.0, 0.0), FVector(44.2, 18.0, -21.5), FVector(0.066));

	// 발사선(디버그 선)을 그릴지. 박힌 못은 판자의 못 머리(ASOMaterial::AddNailMark)로 표시된다
	UPROPERTY(EditDefaultsOnly, Category = "NailGun|Visual")
	bool bDrawDebugNail = false;

private:
	UFUNCTION(Server, Reliable)
	void Server_SetEquipped(bool bNewEquipped);

	UFUNCTION(Server, Reliable)
	void Server_Fire();

	UFUNCTION(Server, Reliable)
	void Server_RefillFromSlot(int32 SlotIndex);

	// 발사 결과를 쏜 사람에게만 알려 준다 (안내 문구·디버그 선)
	UFUNCTION(Client, Unreliable)
	void Client_ShotResult(ESONailShotResult Result, FVector_NetQuantize Start, FVector_NetQuantize End);

	UFUNCTION()
	void OnRep_Equipped();

	// 서버: 한 발 쏴서 결과를 돌려준다. OutEnd = 선이 끝난 곳
	ESONailShotResult FireOnce(const FVector& Start, const FVector& Direction, FVector& OutEnd);

	bool GetFireView(FVector& OutLocation, FRotator& OutRotation) const;
	void RefreshGunVisual();

	ACharacter* GetOwnerCharacter() const;
	USOInventoryComponent* GetOwnerInventory() const;

	UPROPERTY(ReplicatedUsing = OnRep_Equipped)
	bool bEquipped = false;

	// 탄창 = 못 개수 (서버가 관리, 모두에게 복제)
	UPROPERTY(Replicated)
	int32 Magazine = 0;

	// 마지막으로 충전한 못 아이템 ID (서버 전용, 접합 기록용)
	FName LoadedItemID = NAME_None;

	// 서버: 마지막으로 쏜 시각 (연사 제한)
	double LastFireTime = -1000.0;

	ESONailShotResult LastShotResult = ESONailShotResult::None;
	double LastShotClientTime = -1000.0;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> GunMeshComponent;
};
