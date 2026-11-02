// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOInventoryTypes.h"
#include "SOInventoryComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnInventorySlotsChanged);

class ASOPickupItem;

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

public:
	UPROPERTY(BlueprintAssignable, Category = "Inventory")
	FOnInventorySlotsChanged OnInventorySlotsChanged;

protected:
	UFUNCTION()
	void OnRep_InventorySlots();

private:
	void NotifyInventoryChanged();

public:
	UFUNCTION(BlueprintPure, Category = "Inventory")
	const TArray<FInventorySlot>& GetInventorySlots() const { return InventorySlots; }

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
	
};
