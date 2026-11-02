// Fill out your copyright notice in the Description page of Project Settings.


#include "SOInventoryComponent.h"
#include "Net/UnrealNetwork.h"
#include "../SOItem/SOPickupItem.h"
#include "../SOInventory/SOBackpack.h"
#include "EngineUtils.h"

// Sets default values for this component's properties
USOInventoryComponent::USOInventoryComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = false;
	
	SetIsReplicatedByDefault(true);
	// ...
}

void USOInventoryComponent::BeginPlay()
{
	Super::BeginPlay();

	if (GetOwner()->HasAuthority())
	{
		InventorySlots.SetNum(SlotCount);
	}
}

void USOInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// Replicate to everyone
	DOREPLIFETIME(ThisClass, InventorySlots);
	DOREPLIFETIME(ThisClass, EquippedBackpack);
}

void USOInventoryComponent::OnRep_InventorySlots()
{
	NotifyInventoryChanged();
}

void USOInventoryComponent::OnRep_EquippedBackpack()
{
	NotifyInventoryChanged();
}

void USOInventoryComponent::NotifyInventoryChanged()
{
	OnInventorySlotsChanged.Broadcast();
}

int32 USOInventoryComponent::FindEmptySlotIndex() const
{
	for (int32 Index = 0; Index < InventorySlots.Num(); ++Index)
	{
		if (InventorySlots[Index].IsEmpty())
		{
			return Index;
		}
	}

	return INDEX_NONE;
}

const FSOItemData* USOInventoryComponent::FindItemData(const FName& ItemID) const
{
	if (!ItemDataTable || ItemID.IsNone())
	{
		return nullptr;
	}
	return ItemDataTable->FindRow<FSOItemData>(ItemID, TEXT("FindItemData"));
}

int32 USOInventoryComponent::FindStackableSlotIndex(FName ItemID) const
{
	const FSOItemData* ItemData = FindItemData(ItemID);

	if (!ItemData)
	{
		return INDEX_NONE;
	}

	if (ItemData->MaxStackSize <= 1)
	{
		return INDEX_NONE;
	}

	for (int32 Index = 0; Index < InventorySlots.Num(); ++Index)
	{
		const FInventorySlot& Slot = InventorySlots[Index];

		if (!Slot.IsLocked() && Slot.ItemID == ItemID && Slot.Quantity < ItemData->MaxStackSize)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

int32 USOInventoryComponent::AddItemToSlot(int32 SlotIndex, FName ItemID, int32 Quantity, int32 RemainingAmount)
{
	if (!GetOwner()->HasAuthority() || !InventorySlots.IsValidIndex(SlotIndex))
	{
		return Quantity;
	}

	const FSOItemData* ItemData = FindItemData(ItemID);

	if (!ItemData)
	{
		return Quantity;
	}

	FInventorySlot& Slot = InventorySlots[SlotIndex];

	if (Slot.IsLocked())
	{
		return Quantity;
	}

	if (Slot.IsEmpty())
	{
		int32 AddAmount = FMath::Min(Quantity, ItemData->MaxStackSize);

		Slot.ItemID = ItemID;
		Slot.Quantity = AddAmount;
		Slot.RemainingAmount = RemainingAmount;

		NotifyInventoryChanged();

		return Quantity - AddAmount;
	}

	else if (Slot.ItemID == ItemID)
	{
		int32 Space = ItemData->MaxStackSize - Slot.Quantity;
		int32 AddAmount = FMath::Min(Space, Quantity);

		Slot.Quantity += AddAmount;

		NotifyInventoryChanged();
		return Quantity - AddAmount;
	}

	return Quantity;

}

void USOInventoryComponent::TryPickup(ASOPickupItem* PickupItem)
{
	if (!GetOwner()->HasAuthority())
	{
		return;
	}


	if (!IsValid(PickupItem))
	{
		return;
	}

	float Distance = FVector::Dist(GetOwner()->GetActorLocation(), PickupItem->GetActorLocation());

	if (Distance > MaxPickupDistance)
	{
		return;
	}

	USOInventoryComponent* BackpackInventory = nullptr;
	if (EquippedBackpack)
	{
		BackpackInventory = EquippedBackpack->GetInventoryComponent();
	}

	FName ItemID = PickupItem->GetItemID();
	int32 LeftCount = PickupItem->GetQuantity();
	int32 RemainingAmount = PickupItem->GetRemainingAmount();

	while (LeftCount > 0)
	{
		USOInventoryComponent* TargetInventory = this;
		int32 SlotIndex = TargetInventory->FindStackableSlotIndex(ItemID);

		if (SlotIndex == INDEX_NONE && BackpackInventory)
		{
			TargetInventory = BackpackInventory;
			SlotIndex = BackpackInventory->FindEmptySlotIndex();
		}

		if (SlotIndex == INDEX_NONE)
		{
			TargetInventory = this;
			SlotIndex = FindEmptySlotIndex();
		}

		if (SlotIndex == INDEX_NONE && BackpackInventory)
		{
			TargetInventory = BackpackInventory;
			SlotIndex = BackpackInventory->FindEmptySlotIndex();
		}

		if (SlotIndex == INDEX_NONE)
		{
			break;
		}

		int32 BeforeCount = LeftCount;

		LeftCount = TargetInventory->AddItemToSlot(SlotIndex, ItemID, LeftCount, RemainingAmount);

		if (LeftCount == BeforeCount)
		{
			break;
		}
	}

	if (LeftCount == 0)
	{
		PickupItem->Destroy();
	}
	else
	{
		PickupItem->SetQuantity(LeftCount);
	}
}

void USOInventoryComponent::RequestPickup()
{
	ASOPickupItem* NearestItem = nullptr;
	float NearesDistance = MaxPickupDistance;

	for (TActorIterator<ASOPickupItem> It(GetWorld()); It; ++It)
	{
		ASOPickupItem* Item = *It;

		float Distance = FVector::Dist(GetOwner()->GetActorLocation(), Item->GetActorLocation());

		if (Distance < NearesDistance)
		{
			NearesDistance = Distance;
			NearestItem = Item;
		}
	}

	if (NearestItem)
	{
		Server_TryPickup(NearestItem);
	}
}

void USOInventoryComponent::TryEquipBackpack(ASOBackpack* Backpack)
{
	if (!GetOwner()->HasAuthority() || !IsValid(Backpack))
	{
		return;
	}

	float Distance = FVector::Dist(GetOwner()->GetActorLocation(), Backpack->GetActorLocation());

	if (Distance > MaxPickupDistance)
	{
		return;
	}

	if (EquippedBackpack)
	{
		return;
	}

	if (Backpack->GetAttachParentActor())
	{
		return;
	}

	EquippedBackpack = Backpack;
	Backpack->Equip(GetOwner());
	NotifyInventoryChanged();
}

void USOInventoryComponent::RequestEquipBackpack()
{
	ASOBackpack* NearestBackpack = nullptr;
	float NearestDistance = MaxPickupDistance;

	for (TActorIterator<ASOBackpack> It(GetWorld()); It; ++It)
	{
		ASOBackpack* Backpack = *It;

		if (Backpack->GetAttachParentActor())
		{
			continue;
		}

		float Distance = FVector::Dist(GetOwner()->GetActorLocation(), Backpack->GetActorLocation());

		if (Distance < NearestDistance)
		{
			NearestDistance = Distance;
			NearestBackpack = Backpack;
		}
	}

	if (NearestBackpack)
	{
		Server_TryEquipBackpack(NearestBackpack);
	}
}

void USOInventoryComponent::Server_TryEquipBackpack_Implementation(ASOBackpack* Backpack)
{
	TryEquipBackpack(Backpack);
}

void USOInventoryComponent::Server_TryPickup_Implementation(ASOPickupItem* PickupItem)
{
	TryPickup(PickupItem);
}



