// SOPlayerCharacter.h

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
class USOBondGunComponent;

UCLASS()
class CH4_API ASOPlayerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASOPlayerCharacter();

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

	// 판자 등 자재를 들 때 기준이 되는 "손 위치".
	// ASOMaterial이 캐릭터에서 Component Tag가 "GrabPoint"인 SceneComponent를 찾아 운반 위치를 계산하므로,
	// 이 컴포넌트(또는 같은 태그를 가진 다른 컴포넌트)가 없으면 판자를 잡아도 들어 올리지 못한다.
	// 운반 위치 = 이 컴포넌트 위치 + 조준 방향 * CarryForwardOffset (SOMaterial.cpp)
	// 높이·위치는 BP_SOPlayerCharacter에서 이 컴포넌트를 옮겨 조정하면 된다.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> GrabPointComp;

	// 본드건: 슬롯 키로 장착, 좌클릭 길게로 판자 끝과 벽·땅 사이에 본드를 뿌려 접합
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | Component", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USOBondGunComponent> BondGunComp;
#pragma endregion

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Character | State")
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
protected:
	virtual void BeginPlay() override;

	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	virtual void Landed(const FHitResult& Hit) override;

public:
	void SetState(ECurrentPlayerState Temp);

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
	TObjectPtr<UInputAction> PickupAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> InventoryAction;

	// E: 판자 잡기/놓기 토글. 지지 중이거나 잡을 판자가 없으면 길게 눌러 접합
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> InteractionAction;

	// R: 들고 있는 판자를 지지(고정) ↔ 지지 해제 후 다시 들기 (IA_Support, Boolean)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> SupportAction;

	// Left Alt 누르는 동안: 마우스 위아래가 카메라 대신 들고 있는 판자를 기울임 (IA_CarryRotate, Boolean)
	// 마우스를 위로 올리면 캐릭터 기준 반대쪽 끝이 올라간다. 좌우 회전은 하지 않는다.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> CarryRotateAction;

	// 마우스 휠: 들고 있는 판자를 멀리/가까이 (IA_CarryDistance, Axis1D, Mouse Wheel Axis)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> CarryDistanceAction;

	// 휠 한 칸당 거리 변화(cm). 휠을 위로 굴리면 멀어진다 (음수로 두면 반대)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	float CarryDistanceStep = 15.f;

	// Alt 기울이기 방향이 반대로 느껴지면 켠다
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	bool bInvertCarryPitch = false;

	// 슬롯 선택 키. 배열 순서 = 내 인벤토리 슬롯 번호 (0번 = 키 1, 1번 = 키 2)
	// 접합 아이템(본드)이 든 슬롯을 고르면 본드건 장착, 같은 키를 다시 누르면 해제
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TArray<TObjectPtr<UInputAction>> EquipSlotActions;
#pragma endregion

protected:
	void HandleMoveInput(const FInputActionValue& InValue);
	
	void HandleStopMoveInput(const FInputActionValue& InValue);

	void HandleLookInput(const FInputActionValue& InValue);

	void HandleJumpInput(const FInputActionValue& InValue);

	void HandleRunInput(const FInputActionValue& InValue);

	void HandleStopRunInput(const FInputActionValue& InValue);

	void HandleActionInput(const FInputActionValue& InValue);

	void HandleStopActionInput(const FInputActionValue& InValue);

	void HandlePickupInput(const FInputActionValue& InValue);

	void HandleInventoryInput(const FInputActionValue& InValue);
	
	void HandleInteractionInput(const FInputActionValue& InValue);

	void HandleSupportInput(const FInputActionValue& InValue);

	void HandleCarryRotateInput(const FInputActionValue& InValue);

	void HandleCarryDistanceInput(const FInputActionValue& InValue);

	void HandleEquipSlotInput(int32 SlotIndex);

private:
	// 본드건으로 좌클릭을 누르고 있는지 (뗄 때 분사 중지를 보내기 위해)
	bool bBondSprayHeld = false;

	// 이번 E 입력이 접합을 시작했는지. 뗄 때 접합 완료/취소를 보낼지 판단한다.
	bool bInteractionStartedJoin = false;

	// Alt(회전 키)를 누르고 있는지. HandleLookInput이 카메라 대신 판자 회전으로 보낸다.
	bool bCarryRotateHeld = false;
#pragma endregion
protected:
	void HoldingObj();

	void DropObj();

	void ExitPipe();

	bool IsPipeInFront();


	UFUNCTION(Server, Reliable)
	void Server_DoLauch(FVector Velocity);
};
