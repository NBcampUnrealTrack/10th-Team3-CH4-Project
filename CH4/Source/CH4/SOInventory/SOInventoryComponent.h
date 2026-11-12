// ============================================================================
// SOInventoryComponent.h
//
// [통합 작업(integration/2026-11-11)에서 추가·변경된 부분]
//   - CanConsumeRemainingAmount / ConsumeRemainingAmount : 남은 양을 쓰는 아이템(본드)을 조금씩 사용
//       → USOBondGunComponent가 폼 한 방울마다 호출
//   - AddItemToSlot : 남은 양을 쓰는 아이템을 빈 슬롯에 넣을 때 남은 양이 0이면 MaxRemainingAmount로 채움
//
// [알려진 문제 (보류)]
//   본드 잔량 바(PB_Remaining)가 아직 표시되지 않음. DT_Item의 Bond 행(Consume Remaining,
//   Max Remaining Amount)과 픽업 경로를 함께 확인해야 함
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOInventoryTypes.h"
#include "SOInventoryComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnInventorySlotsChanged);

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	USOInventoryComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(ReplicatedUsing = OnRep_InventorySlots)
	TArray<FInventorySlot> InventorySlots;

	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	int32 SlotCount = 2;

	UPROPERTY(ReplicatedUsing = OnRep_EquippedBackpack)
	TObjectPtr<ASOBackpack> EquippedBackpack;

public:
	UPROPERTY(BlueprintAssignable, Category = "Inventory")
	FOnInventorySlotsChanged OnInventorySlotsChanged;

protected:
	UFUNCTION()
	void OnRep_InventorySlots();

	UFUNCTION()
	void OnRep_EquippedBackpack();

private:
	void NotifyInventoryChanged();

public:
	UFUNCTION(BlueprintPure, Category = "Inventory")
	const TArray<FInventorySlot>& GetInventorySlots() const { return InventorySlots; }

	UFUNCTION(BlueprintPure, Category = "Inventory")
	ASOBackpack* GetEquippedBackpack() const { return EquippedBackpack; }

	int32 FindEmptySlotIndex() const;

private:
	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	TObjectPtr<UDataTable> ItemDataTable;

	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	float MaxPickupDistance = 300.f;

public:
	const FSOItemData* FindItemData(const FName& ItemID) const;

	int32 FindStackableSlotIndex(FName ItemID) const;
	
	int32 AddItemToSlot(int32 SlotIndex, FName ItemID, int32 Quantity, int32 RemainingAmount);

public:
	UFUNCTION(Server, Reliable)
	void Server_TryPickup(ASOPickupItem* PickupItem);

	void TryPickup(ASOPickupItem* PickupItem);

	UFUNCTION(BlueprintCallable, Category = "Inventory")
	void RequestPickup();

	void TryEquipBackpack(ASOBackpack* Backpack);

	UFUNCTION(Server, Reliable)
	void Server_TryEquipBackpack(ASOBackpack* Backpack);
	
	UFUNCTION(BlueprintCallable, Category = "Inventory")
	void RequestEquipBackpack();

	bool TryLockSlot(int32 SlotIndex, EInventoryLockType LockType, APlayerState* Locker);
	void UnlockSlot(int32 SlotIndex, APlayerState* Locker);
	void RemoveFromSlot(int32 SlotIndex, int32 Amount);
	const FInventorySlot* GetSlot(int32 SlotIndex) const;

	bool CanAccessInventory(const USOInventoryComponent* Inventory) const;

	// 남의 배낭을 열고 다룰 수 있는 거리 (서버 CanAccessInventory와 같은 값. 클라 UI가 미리 판단할 때 사용)
	float GetMaxBackpackAccessDistance() const { return MaxBackpackAccessDistance; }

	bool CanConsumeForJoint(int32 SlotIndex) const;
	bool ConsumeForJoint(int32 SlotIndex);

	// 남은 양(RemainingAmount)을 쓰는 아이템(본드 등)을 Amount만큼 조금씩 쓴다. 본드건 분사용
	// 남은 양이 0이 되면 같은 슬롯의 다음 개수로 넘어가고, 다 쓰면 슬롯을 비운다
	bool CanConsumeRemainingAmount(int32 SlotIndex, int32 Amount) const;
	bool ConsumeRemainingAmount(int32 SlotIndex, int32 Amount);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_BeginDrag(USOInventoryComponent* SourceInventory, int32 SourceSlot);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_EndDrag(USOInventoryComponent* SourceInventory, int32 SourceSlot, USOInventoryComponent* TargetInventory, int32 TargetSlot);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_CancelDrag(USOInventoryComponent* SourceInventory, int32 SourceSlot);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_DropSlot(USOInventoryComponent* SourceInventory, int32 SourceSlot);

	// G 키: 내 인벤토리 SlotIndex의 아이템을 통째로 바닥에 버린다 (드래그 없이 바로)
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_DropOwnSlot(int32 SlotIndex);

private:
	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	float MaxBackpackAccessDistance = 300.f;

	APlayerState* GetOwnerPlayerState() const;

};
