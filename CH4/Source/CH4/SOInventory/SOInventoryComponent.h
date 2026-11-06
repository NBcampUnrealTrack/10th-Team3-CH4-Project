// Fill out your copyright notice in the Description page of Project Settings.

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

	bool CanConsumeForJoint(int32 SlotIndex) const;
	bool ConsumeForJoint(int32 SlotIndex);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_BeginDrag(USOInventoryComponent* SourceInventory, int32 SourceSlot);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_EndDrag(USOInventoryComponent* SourceInventory, int32 SourceSlot, USOInventoryComponent* TargetInventory, int32 TargetSlot);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_CancelDrag(USOInventoryComponent* SourceInventory, int32 SourceSlot);

	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Inventory")
	void Server_DropSlot(USOInventoryComponent* SourceInventory, int32 SourceSlot);

private:
	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	float MaxBackpackAccessDistance = 300.f;

	APlayerState* GetOwnerPlayerState() const;

};
