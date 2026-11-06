// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOMaterialInteractionComponent.generated.h"

class ASOMaterial;
class ACharacter;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSupportChanged, bool, bIsSupporting);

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
	Interrupted     // 작업 도중 조건이 깨짐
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

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestRelease();

	void ForceRelease();

	UFUNCTION(BlueprintPure, Category = "Material")
	ASOMaterial* GetCarriedMaterial() const { return CarriedMaterial; }

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestToggleSupport();

	UFUNCTION(BlueprintPure, Category = "Material")
	ASOMaterial* GetSupportedMaterial() const { return SupportedMaterial; }

	UFUNCTION(BlueprintPure, Category = "Material")
	bool IsSupporting() const { return SupportedMaterial != nullptr; }

	UPROPERTY(BlueprintAssignable, Category = "Material")
	FOnSupportChanged OnSupportChanged;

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

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION(Server, Reliable)
	void Server_Grab(ASOMaterial* Material);

	UFUNCTION(Server, Reliable)
	void Server_Release();

	void TryGrab(ASOMaterial* Material);
	void ReleaseCarried(bool bForced);

	UFUNCTION(Server, Reliable)
	void Server_BeginSupport();

	UFUNCTION(Server, Reliable)
	void Server_EndSupport();

	void BeginSupport();
	void EndSupport();
	void CheckSupportMove();
	void NotifySupportChanged();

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

	FVector SupportStartLocation = FVector::ZeroVector;
	FTimerHandle SupportCheckTimer;

private:
	UFUNCTION(Server, Reliable)
	void Server_BeginJoin(ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex);

	UFUNCTION(Server, Reliable)
	void Server_CompleteJoin();

	UFUNCTION(Server, Reliable)
	void Server_CancelJoin();

	UFUNCTION(Client, Reliable)
	void Client_JoinRejected(EJoinRejectReason Reason);

	void BeginJoin(ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex);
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

	UPROPERTY(EditDefaultsOnly, Category = "Joint")
	float JoinTimeTolerance = 0.1f;

	TWeakObjectPtr<ASOMaterial> JoinMaterial;
	TWeakObjectPtr<USOInventoryComponent> JoinInventory;
	int32 JoinSlotIndex = INDEX_NONE;
	int32 JoinEndIndex = INDEX_NONE;
	double JoinStartTime = 0.0;

	bool bLocalJoinRequested = false;
};
