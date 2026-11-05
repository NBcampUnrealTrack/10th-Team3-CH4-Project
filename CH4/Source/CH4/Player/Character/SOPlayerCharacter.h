// SOPlayerCharacter.h

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "InputActionValue.h"
#include "Player/State/SOPlayerState.h"
#include "SOPlayerCharacter.generated.h"

class UInputAction;
class UInputMappingContext;

UCLASS()
class CH4_API ASOPlayerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ASOPlayerCharacter();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<class UCameraComponent> CameraComponent;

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

	
#pragma endregion
protected:
	void HoldingObj();

	void DropObj();

	void ExitPipe();

	bool IsPipeInFront();

#pragma region LedgeGrab
private:
	UPROPERTY(BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	bool bIsGrabbed;

	FVector TargetGrabLocation;
	FRotator TargetGrabRotation;

	FTimerHandle GrabTraceTimerHandle;
	FTimerHandle GrabTransitionTimerHandle;

private:
	void StartGrabTrace();

	void StopGrabTrace();

	void GrabTrace();

	void UpdateGrabTransition();

	void DetachLedge();
#pragma endregion

};
