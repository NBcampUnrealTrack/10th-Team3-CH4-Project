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

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character | Input")
	TObjectPtr<UInputAction> InteractionAction;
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
#pragma endregion
protected:
	void HoldingObj();

	void DropObj();

	void ExitPipe();

	bool IsPipeInFront();


	UFUNCTION(Server, Reliable)
	void Server_DoLauch(FVector Velocity);
};
