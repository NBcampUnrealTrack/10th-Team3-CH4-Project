// ============================================================================
// SOPlayerCharacter.h
//
// [통합 작업(integration/2026-11-11)에서 추가·변경된 부분]
//   - GrabPointComp ("GrabPoint" 태그) : 판자 운반 기준점. 없으면 판자를 들어 올리지 못함
//   - BondGunComp : 본드건(폼건) / NailGunComp : 네일건
//   - 입력 : CarryRotateAction(우클릭), CarryYawAction(우클릭+Q/E), CarryDistanceAction(휠), EquipSlotActions(1~5),
//            DropAction(G), BackpackAction(Tab)
//
// [키 배치] (2026-11-12 개편. 액션↔키 연결은 IMC_PlayerController)
//   1          : 빈손
//   2          : 본드건 (판자를 들고 있으면 판자를 놓고 꺼냄)
//   3          : 네일건 (판자를 들고 있으면 판자를 놓고 꺼냄)
//   4, 5       : 인벤토리 슬롯 0, 1의 아이템을 손에 듦. 배낭 안 아이템은 바로 고를 수 없음
//                (같은 키를 다시 누르면 빈손)
//   좌클릭     : 손 슬롯에 따라 - 빈손: 등반 / 본드건: 폼 분사 / 네일건: 못 한 발
//                / 본드·못 아이템: 본드건·네일건 탄창 충전
//                판자를 들고 있으면 길게 눌러 그 자리에 받치기 (떼면 다시 듦. so.SupportToggle 1이면 토글)
//   (고정)     팀원이 들고 대고 있는 판자에도 본드·못으로 고정할 수 있다 (고정되면 그 사람 손에서 빠짐)
//   E          : 상호작용 - 판자 잡기 ↔ 놓기 → 고정된 판자면 길게 눌러 해체(2초, 떼면 취소)
//                → 앞에 배낭 멘 팀원이 있으면 그 배낭 열기/닫기 → 아니면 아이템 줍기·배낭 메기
//                해체: 접합이 모두 풀리고 판자가 75%로 짧아져 떨어진다. 2번 해체된 판자를 또 해체하면 부서진다
//   우클릭     : 들고 있는 판자 - 마우스 위아래로 기울이기 (IA_CarryRotate), Q/E로 좌우 돌리기 (IA_CarryYaw)
//   휠         : 판자를 멀리/가까이
//   G          : 손에 든 4·5번 아이템 버리기 (본드건·네일건은 못 버림)
//   Tab        : 내 배낭 패널 열기/닫기 (배낭 슬롯은 열었을 때만 보임, 커서 표시)
//   등반(파이프·턱 잡기)은 빈손일 때만 된다
//
// [연결된 곳]
//   USOMaterialInteractionComponent, USOBondGunComponent, USONailGunComponent, USOInventoryComponent
//
// [에디터에서 조절]
//   BP_SOPlayerCharacter > Class Defaults > Character | Input (액션 지정, 휠 한 칸 거리, 기울기 반전)
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InputActionValue.h"
#include "Player/State/SOPlayerState.h"
#include "Player/Component/SOParkourComponent.h"
#include "Player/Component/SOHoldingPipeComponent.h"

#include "SOPlayerCharacter.generated.h"

class UInputAction;
class UInputMappingContext;
class USOInventoryComponent;
class USOMaterialInteractionComponent;
class USOExtendHandComponent;
class USOBondGunComponent;
class USONailGunComponent;

// 지금 손에 든 것. 키 1~5와 1:1 (EquipSlotActions 배열 순서)
UENUM(BlueprintType)
enum class ESOHandSlot : uint8
{
	Empty		UMETA(DisplayName = "빈손"),		// 키 1
	BondGun		UMETA(DisplayName = "본드건"),		// 키 2
	NailGun		UMETA(DisplayName = "네일건"),		// 키 3
	Item0		UMETA(DisplayName = "슬롯 1 아이템"),	// 키 4 (인벤토리 슬롯 0)
	Item1		UMETA(DisplayName = "슬롯 2 아이템"),	// 키 5 (인벤토리 슬롯 1)
};

UCLASS()
class CH4_API ASOPlayerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASOPlayerCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

#pragma region Component
protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<class UCameraComponent> CameraComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USOParkourComponent> ParkourComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USOHoldingPipeComponent> HoldingPipeComp;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USOInventoryComponent> InventoryComp;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USOMaterialInteractionComponent> MaterialInteractionComp;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USOExtendHandComponent> ExtendHandComponent;
	// 판자 등 자재를 들 때 기준이 되는 "손 위치".
	// ASOMaterial이 캐릭터에서 Component Tag가 "GrabPoint"인 SceneComponent를 찾아 운반 위치를 계산하므로,
	// 이 컴포넌트(또는 같은 태그를 가진 다른 컴포넌트)가 없으면 판자를 잡아도 들어 올리지 못한다.
	// 운반 위치 = 이 컴포넌트 위치 + 조준 방향 * CarryForwardOffset (SOMaterial.cpp)
	// 높이·위치는 BP_SOPlayerCharacter에서 이 컴포넌트를 옮겨 조정하면 된다.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> GrabPointComp;

	// 본드건: 기본 장비(키 2). 좌클릭 길게로 판자와 벽·땅 사이에 폼을 뿌려 접합.
	// 인벤토리의 "본드" 아이템은 본드건이 아니라 충전용 (4·5로 들고 좌클릭하면 탄창 충전)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USOBondGunComponent> BondGunComp;

	// 네일건: 기본 장비(키 3). 좌클릭 한 발로 판자를 뒤의 벽·바닥에 즉시 고정 (내구도 없음).
	// 인벤토리의 "못" 아이템은 충전용 (4·5로 들고 좌클릭하면 탄창 충전)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USONailGunComponent> NailGunComp;
#pragma endregion

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "Character | State")
	ECurrentPlayerState CharacterState;

	UPROPERTY()
	TObjectPtr<AActor> HeldActor;

	UPROPERTY()
	TObjectPtr<AActor> CurrentPipe;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character | Movement")
	float NormalSpeed;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character | Movement")
	float SpeedMulitplier;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Character | Movement")
	float RunSpeed;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	float AnimSpeed;

	UPROPERTY(Replicated)
	float CurrentAnimSpeed;
protected:
	virtual void BeginPlay() override;

	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	virtual void GetLifetimeReplicatedProps(TArray<class FLifetimeProperty>& OutLifetimeProps) const override;

	virtual void Landed(const FHitResult& Hit) override;

	// 내가 조종하는 캐릭터면 내 화면에서만 머리를 숨긴다 (아래를 볼 때 머리·모자 안쪽이 화면을 가리지 않게)
	virtual void NotifyControllerChanged() override;

	// 1인칭 카메라가 머리 뼈에 붙어 있어서, 조종하는 사람 화면에서만 숨길 뼈 (자식 뼈도 같이 숨는다)
	UPROPERTY(EditDefaultsOnly, Category = "Camera")
	FName FirstPersonHiddenBone = TEXT("head_x");

public:
	USOParkourComponent* GetParkourComponent() const { return ParkourComp;}

	USOHoldingPipeComponent* GetHoldingPipeComponent() const { return HoldingPipeComp; }

	USOExtendHandComponent* GetExtendHandComponent() const { return ExtendHandComponent; }

	float GetCurrentAnimSpeed() { return CurrentAnimSpeed; }

	void SetAnimSpeed(float Temp) { AnimSpeed = Temp; }

	void SetState(ECurrentPlayerState Temp);

	// 입력 차단 시 눌림 상태와 진행 중 요청만 정리한다. 접합 규칙은 컴포넌트가 처리한다.
	void CancelHeldInteractionInput();

	UFUNCTION(BlueprintPure)
	ECurrentPlayerState GetState() { return CharacterState; }

protected:


#pragma region InputSystem
#pragma region InputAction
protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputMappingContext> InputMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> RunAction;
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> ActionAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> RightActionAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> PickupAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> InventoryAction;

	// E: 상호작용 (판자 잡기/놓기, 받치는 중이면 손 놓기, 고정된 판자 길게 눌러 해체, 팀원 배낭, 줍기)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> InteractionAction;

	// 우클릭 누르는 동안: 마우스 위아래가 카메라 대신 들고 있는 판자를 기울임 (IA_CarryRotate, Boolean)
	// 마우스를 위로 올리면 캐릭터 기준 반대쪽 끝이 올라간다. 좌우 회전은 Q/E (CarryYawAction).
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> CarryRotateAction;

	// 마우스 휠: 들고 있는 판자를 멀리/가까이 (IA_CarryDistance, Axis1D, Mouse Wheel Axis)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> CarryDistanceAction;

	// 우클릭 + Q/E: 들고 있는 판자를 좌우로 돌림 (IA_CarryYaw, Axis1D. Q = -1 왼쪽, E = +1 오른쪽)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> CarryYawAction;

	// 우클릭을 누르고 판자를 들고 있는 동안만 켜는 매핑 (IMC_CarryRotate). 이때 E는 상호작용 대신 회전으로 쓰인다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<class UInputMappingContext> CarryRotateMappingContext;

	// Q/E 좌우 회전 빠르기 (도/초)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input", meta = (ClampMin = "1.0"))
	float CarryYawSpeed = 90.f;

	// 휠 한 칸당 거리 변화(cm). 휠을 위로 굴리면 멀어진다 (음수로 두면 반대)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	float CarryDistanceStep = 15.f;

	// 우클릭 기울이기 방향이 반대로 느껴지면 켠다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	bool bInvertCarryPitch = false;

	// 손 슬롯 키. 배열 순서 = ESOHandSlot 순서
	// [0] IA_EquipSlot1(1 빈손) [1] IA_EquipSlot2(2 본드건) [2] IA_EquipSlot3(3 네일건)
	// [3] IA_EquipSlot4(4 슬롯 0 아이템) [4] IA_EquipSlot5(5 슬롯 1 아이템)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TArray<TObjectPtr<UInputAction>> EquipSlotActions;

	// G: 손에 든 4·5번 아이템 버리기 (IA_Drop)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> DropAction;

	// Tab: 내 배낭 패널 열기/닫기 (IA_Backpack)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> BackpackAction;

	// 판자를 손으로 잡고(지지) 있는 동안 초당 깎이는 스태미나. 0이 되면 자동으로 놓친다 (최대 100 기준 8이면 약 12초)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Support")
	float SupportStaminaDrainPerSec = 8.f;
#pragma endregion

protected:
	void HandleMoveInput(const FInputActionValue& InValue);
	
	void HandleStopMoveInput(const FInputActionValue& InValue);

	void HandleLookInput(const FInputActionValue& InValue);

	void HandleJumpInput(const FInputActionValue& InValue);

	void HandleRunInput(const FInputActionValue& InValue);

	void HandleStopRunInput(const FInputActionValue& InValue);

	void HandleActionInput(const FInputActionValue& InValue);

	void HandleRightActionInput(const FInputActionValue& InValue);

	void HandleStopActionInput(const FInputActionValue& InValue);

	void HandlePickupInput(const FInputActionValue& InValue);

	void HandleInventoryInput(const FInputActionValue& InValue);
	
	void HandleInteractionInput(const FInputActionValue& InValue);

	void HandleCarryRotateInput(const FInputActionValue& InValue);

	void HandleCarryDistanceInput(const FInputActionValue& InValue);

	void HandleCarryYawInput(const FInputActionValue& InValue);

	// 우클릭 회전 중 Q/E 매핑 켜기/끄기 (소유 클라이언트)
	void SetCarryRotateMappingActive(bool bActive);

	// 우클릭을 누르고 있고 판자를 들고 있으면 Q/E 매핑을 켜고, 아니면 끈다
	void SyncCarryRotateMapping();

	FTimerHandle CarryRotateSyncTimer;

	// 키 1~5. KeyIndex = EquipSlotActions 배열 번호 = ESOHandSlot 값
	void HandleEquipSlotInput(int32 KeyIndex);

	void HandleDropInput(const FInputActionValue& InValue);

	void HandleBackpackInput(const FInputActionValue& InValue);

public:
	// 지금 손에 든 것 (소유 클라이언트 기준). HUD 등에서 읽는다
	UFUNCTION(BlueprintPure, Category = "Character | Hand")
	ESOHandSlot GetHandSlot() const { return HandSlot; }

	// 우클릭(판자 회전 키)을 누르고 있는지 (소유 클라이언트). HUD 조작 힌트가 읽는다
	bool IsCarryRotateHeld() const { return bCarryRotateHeld; }

	// 손 슬롯 바꾸기 (소유 클라이언트). 본드건 장착/해제, 판자 놓기를 함께 처리한다
	void SelectHandSlot(ESOHandSlot NewSlot);

protected:
	// 손 슬롯이 아이템(4, 5)이면 그 인벤토리 슬롯 번호, 아니면 INDEX_NONE
	static int32 HandSlotToInventoryIndex(ESOHandSlot InSlot);

	// 손에 든 아이템 사용 (좌클릭). 본드 아이템이면 본드건 탄창 충전
	void UseHeldItem();

	// 손으로 지지(판자를 든 채 좌클릭 길게). 지지 시작/종료 알림 (USOMaterialInteractionComponent::OnSupportChanged).
	// 소유 클라이언트에서 스태미나 소모를 켜고 끄며, 지지 중에는 이동·점프를 막는다
	UFUNCTION()
	void HandleSupportChanged(bool bIsSupporting);

	// 지지 중 0.1초마다: 스태미나 소모 유지, 0이면 자동으로 손을 놓는다
	void CheckSupportStamina();

	bool IsSupportingMaterial() const;

private:
	FTimerHandle SupportStaminaTimer;

	// 판자를 든 채 좌클릭을 누르고 있는지 (떼면 받치기를 끝낸다)
	bool bSupportHeld = false;

	// 지금 손에 든 것 (소유 클라이언트가 관리. 서버가 알아야 하는 본드건 장착은 BondGunComp가 복제)
	ESOHandSlot HandSlot = ESOHandSlot::Empty;

	// 본드건으로 좌클릭을 누르고 있는지 (뗄 때 분사 중지를 보내기 위해)
	bool bBondSprayHeld = false;

	// 아이템을 든 채 좌클릭을 누르고 있는지 (한 번 누를 때 한 번만 사용)
	bool bItemUseHeld = false;

	// 네일건으로 좌클릭을 누르고 있는지 (한 번 누를 때 한 발)
	bool bNailFireHeld = false;

	// 이번 E 입력이 해체를 시작했는지 (떼면 취소 요청)
	bool bDismantleHeld = false;


	// 우클릭(회전 키)을 누르고 있는지. HandleLookInput이 카메라 대신 판자 기울이기로 보낸다.
	bool bCarryRotateHeld = false;

	// IMC_CarryRotate를 켜 두었는지
	bool bCarryRotateMappingActive = false;
#pragma endregion
public:
	UPROPERTY(ReplicatedUsing = OnRep_Something)
	uint8 bHasSomething : 1;
protected:
	void HoldingObj();

	void DropObj();

	void ExitPipe();

	bool IsPipeInFront();


	void SetSprint(bool Temp);

	void ApplySprint(bool Temp);

	UFUNCTION(Server, Reliable)
	void Server_DoLauch(FVector Velocity);
	
	UFUNCTION(Server, Reliable)
	void Server_SetSprint(bool Temp);

	UFUNCTION(Server, Reliable)
	void Server_GetAnimSpeed(float Temp);

	UFUNCTION()
	void OnRep_Something();

	UFUNCTION(Server, Reliable)
	void Server_SetAnimHasSomething(ESOHandSlot NewSlot);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mesh")
	TObjectPtr<USkeletalMeshComponent> ShadowMesh;
};
