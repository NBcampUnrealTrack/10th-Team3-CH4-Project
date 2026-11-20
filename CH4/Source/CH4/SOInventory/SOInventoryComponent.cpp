// Fill out your copyright notice in the Description page of Project Settings.


#include "SOInventoryComponent.h"
#include "Net/UnrealNetwork.h"
#include "../SOItem/SOPickupItem.h"
#include "../SOInventory/SOBackpack.h"
#include "EngineUtils.h"
#include "Engine/DataTable.h" 
#include "GameFramework/PlayerState.h"	
#include "GameFramework/Pawn.h"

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

		// 남은 양을 쓰는 아이템(본드 등)인데 줍는 아이템에 남은 양이 지정돼 있지 않으면(0) 새것으로 보고 가득 채운다.
		// (BP_Bond 등 픽업 액터의 RemainingAmount 기본값이 0이라, 그대로 두면 줍자마자 빈 본드가 된다)
		if (ItemData->bConsumeRemaining && Slot.RemainingAmount <= 0)
		{
			Slot.RemainingAmount = ItemData->MaxRemainingAmount;
		}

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
			SlotIndex = BackpackInventory->FindStackableSlotIndex(ItemID);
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

bool USOInventoryComponent::TryLockSlot(int32 SlotIndex, EInventoryLockType LockType, APlayerState* Locker)
{
	if (!GetOwner() -> HasAuthority() || !InventorySlots.IsValidIndex(SlotIndex) || !Locker)
	{
		return false;
	}

	FInventorySlot& Slot = InventorySlots[SlotIndex];

	if (Slot.IsLocked() || Slot.IsEmpty())
	{
		return false;
	}

	Slot.LockType = LockType;
	Slot.LockOwner = Locker;
	
	NotifyInventoryChanged();
	return true;
}

void USOInventoryComponent::UnlockSlot(int32 SlotIndex, APlayerState* Locker)
{
	if (!GetOwner()->HasAuthority() || !InventorySlots.IsValidIndex(SlotIndex))
	{
		return;
	}

	FInventorySlot& Slot = InventorySlots[SlotIndex];

	if (Slot.LockOwner != Locker)
	{
		return;
	}

	Slot.LockType = EInventoryLockType::None;
	Slot.LockOwner = nullptr;

	NotifyInventoryChanged();
}

void USOInventoryComponent::RemoveFromSlot(int32 SlotIndex, int32 Amount)
{
	if (!InventorySlots.IsValidIndex(SlotIndex) || !GetOwner()->HasAuthority() || Amount <= 0)
	{
		return;
	}

	FInventorySlot& Slot = InventorySlots[SlotIndex];

	Slot.Quantity -= Amount;

	if (Slot.Quantity <= 0)
	{
		Slot.Clear();
	}

	NotifyInventoryChanged();
}

const FInventorySlot* USOInventoryComponent::GetSlot(int32 SlotIndex) const
{
	if (!InventorySlots.IsValidIndex(SlotIndex))
	{
		return nullptr;
	}

	return &InventorySlots[SlotIndex];
}

void USOInventoryComponent::Server_EndDrag_Implementation(USOInventoryComponent* SourceInventory, int32 SourceSlot, USOInventoryComponent* TargetInventory, int32 TargetSlot)
{
	APlayerState* Me = GetOwnerPlayerState();

	if (!Me || !CanAccessInventory(SourceInventory))
	{
		return;
	}

	const FInventorySlot* Source = SourceInventory->GetSlot(SourceSlot);

	if (!Source || Source->LockOwner != Me || Source -> LockType != EInventoryLockType::Drag)
	{
		return;
	}

	FName ItemID = Source->ItemID;
	int32 Quantity = Source->Quantity;
	int32 RemainingAmount = Source->RemainingAmount;

	bool bSameSlot = (SourceInventory == TargetInventory && SourceSlot == TargetSlot);

	// 다른 아이템이 있는 칸(또는 더 쌓을 수 없는 같은 아이템 칸)에 놓으면 두 칸의 내용을 서로 바꾼다
	if (!bSameSlot && CanAccessInventory(TargetInventory) && TargetInventory->InventorySlots.IsValidIndex(TargetSlot))
	{
		FInventorySlot& TargetSlotRef = TargetInventory->InventorySlots[TargetSlot];
		const FSOItemData* ItemData = SourceInventory->FindItemData(ItemID);
		const bool bCanStack = ItemData && TargetSlotRef.ItemID == ItemID && TargetSlotRef.Quantity < ItemData->MaxStackSize;

		if (!TargetSlotRef.IsEmpty() && !TargetSlotRef.IsLocked() && !bCanStack)
		{
			FInventorySlot& SourceSlotRef = SourceInventory->InventorySlots[SourceSlot];
			const FInventorySlot TargetCopy = TargetSlotRef;

			TargetSlotRef.ItemID = ItemID;
			TargetSlotRef.Quantity = Quantity;
			TargetSlotRef.RemainingAmount = RemainingAmount;

			SourceSlotRef.ItemID = TargetCopy.ItemID;
			SourceSlotRef.Quantity = TargetCopy.Quantity;
			SourceSlotRef.RemainingAmount = TargetCopy.RemainingAmount;
			SourceSlotRef.LockType = EInventoryLockType::None;
			SourceSlotRef.LockOwner = nullptr;

			TargetInventory->NotifyInventoryChanged();
			if (SourceInventory != TargetInventory)
			{
				SourceInventory->NotifyInventoryChanged();
			}
			return;
		}
	}

	if (!bSameSlot && CanAccessInventory(TargetInventory))
	{
		int32 LeftCount = TargetInventory->AddItemToSlot(TargetSlot, ItemID, Quantity, RemainingAmount);
		int32 MovedCount = Quantity - LeftCount;

		SourceInventory->RemoveFromSlot(SourceSlot, MovedCount);
	}

	SourceInventory->UnlockSlot(SourceSlot, Me);
}

void USOInventoryComponent::Server_BeginDrag_Implementation(USOInventoryComponent* SourceInventory, int32 SourceSlot)
{
	if (!CanAccessInventory(SourceInventory))
	{
		return;
	}

	SourceInventory->TryLockSlot(SourceSlot, EInventoryLockType::Drag, GetOwnerPlayerState());
}

void USOInventoryComponent::Server_CancelDrag_Implementation(USOInventoryComponent* SourceInventory, int32 SourceSlot)
{
	if (!SourceInventory)
	{
		return;
	}

	SourceInventory->UnlockSlot(SourceSlot, GetOwnerPlayerState());
}

void USOInventoryComponent::Server_DropSlot_Implementation(USOInventoryComponent* SourceInventory, int32 SourceSlot)
{
	APlayerState* Me = GetOwnerPlayerState();

	if (!Me || !CanAccessInventory(SourceInventory))
	{
		return;
	}

	const FInventorySlot* Source = SourceInventory->GetSlot(SourceSlot);

	if (!Source || Source->LockOwner != Me || Source->LockType != EInventoryLockType::Drag)
	{
		return;
	}

	FName ItemID = Source->ItemID;
	int32 Quantity = Source->Quantity;
	int32 RemainingAmount = Source->RemainingAmount;

	const FSOItemData* ItemData = SourceInventory->FindItemData(ItemID);

	if (!ItemData || !ItemData->PickupClass)
	{
		SourceInventory->UnlockSlot(SourceSlot, Me);
		return;
	}

	FVector DropLocation = GetOwner()->GetActorLocation() + GetOwner()->GetActorForwardVector() * 50.f - FVector(0.f, 0.f, 80.f);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	ASOPickupItem* Dropped = GetWorld()->SpawnActor<ASOPickupItem>(ItemData->PickupClass, DropLocation, FRotator::ZeroRotator, SpawnParams);

	if (!Dropped)
	{
		SourceInventory->UnlockSlot(SourceSlot, Me);
		return;
	}

	Dropped->InitItem(ItemID, Quantity, RemainingAmount);
	SourceInventory->RemoveFromSlot(SourceSlot, Quantity);
}

void USOInventoryComponent::Server_DropOwnSlot_Implementation(int32 SlotIndex)
{
	// 드래그 버리기(Server_DropSlot)는 드래그 잠금이 걸린 슬롯만 받으므로, 여기서 잠그고 같은 처리를 재사용한다
	APlayerState* Me = GetOwnerPlayerState();
	if (!Me || !TryLockSlot(SlotIndex, EInventoryLockType::Drag, Me))
	{
		return;
	}
	Server_DropSlot_Implementation(this, SlotIndex);
}

bool USOInventoryComponent::CanAccessInventory(const USOInventoryComponent* Inventory) const
{
	if (!Inventory)
	{
		return false;
	}

	if (Inventory == this)
	{
		return true;
	}

	ASOBackpack* Backpack = Cast<ASOBackpack>(Inventory->GetOwner());

	if (!Backpack)
	{
		return false;
	}

	float Distance = FVector::Dist(GetOwner()->GetActorLocation(), Backpack->GetActorLocation());

	return Distance <= MaxBackpackAccessDistance;
}

bool USOInventoryComponent::CanConsumeForJoint(int32 SlotIndex) const
{
	const FInventorySlot* Slot = GetSlot(SlotIndex);

	if (!Slot || Slot ->IsEmpty())
	{
		return false;
	}

	const FSOItemData* ItemData = FindItemData(Slot->ItemID);

	if (!ItemData || !ItemData->bIsJointItem)
	{
		return false;
	}

	if (ItemData->bConsumeRemaining)
	{
		return Slot->RemainingAmount >= ItemData->JoinCost;
	}

	return Slot->Quantity >= ItemData->JoinCost;
}

bool USOInventoryComponent::ConsumeForJoint(int32 SlotIndex)
{

	if (!GetOwner()->HasAuthority() || !CanConsumeForJoint(SlotIndex))
	{
		return false;
	}

	FInventorySlot& Slot = InventorySlots[SlotIndex];

	const FSOItemData* ItemData = FindItemData(Slot.ItemID);

	if (ItemData->bConsumeRemaining)
	{
		Slot.RemainingAmount -= ItemData->JoinCost;

		if (Slot.RemainingAmount <= 0)
		{
			Slot.Quantity -= 1;
			Slot.RemainingAmount = ItemData->MaxRemainingAmount;
		}
	}
	else
	{
		Slot.Quantity -= ItemData->JoinCost;
	}

	if (Slot.Quantity <= 0)
	{
		Slot.Clear();
	}

	NotifyInventoryChanged();
	return true;
}

APlayerState* USOInventoryComponent::GetOwnerPlayerState() const
{
	APawn* Pawn = Cast<APawn>(GetOwner());

	return Pawn ? Pawn->GetPlayerState() : nullptr;
}

void USOInventoryComponent::Server_TryEquipBackpack_Implementation(ASOBackpack* Backpack)
{
	TryEquipBackpack(Backpack);
}

void USOInventoryComponent::Server_TryPickup_Implementation(ASOPickupItem* PickupItem)
{
	TryPickup(PickupItem);
}




bool USOInventoryComponent::CanConsumeRemainingAmount(int32 SlotIndex, int32 Amount) const
{
	const FInventorySlot* Slot = GetSlot(SlotIndex);
	if (!Slot || Slot->IsEmpty() || Amount <= 0)
	{
		return false;
	}

	const FSOItemData* ItemData = FindItemData(Slot->ItemID);
	if (!ItemData || !ItemData->bConsumeRemaining || ItemData->MaxRemainingAmount <= 0)
	{
		return false;
	}

	// 지금 남은 양 + 같은 슬롯에 쌓인 나머지 개수의 전체 양
	const int64 Total = static_cast<int64>(Slot->RemainingAmount) +
		static_cast<int64>(FMath::Max(Slot->Quantity - 1, 0)) * ItemData->MaxRemainingAmount;
	return Total >= Amount;
}

bool USOInventoryComponent::ConsumeRemainingAmount(int32 SlotIndex, int32 Amount)
{
	if (!GetOwner()->HasAuthority() || !CanConsumeRemainingAmount(SlotIndex, Amount))
	{
		return false;
	}

	FInventorySlot& Slot = InventorySlots[SlotIndex];
	const FSOItemData* ItemData = FindItemData(Slot.ItemID);

	Slot.RemainingAmount -= Amount;

	// 남은 양을 다 쓰면 다음 개수로 넘어간다
	while (Slot.RemainingAmount <= 0 && Slot.Quantity > 0)
	{
		Slot.Quantity -= 1;
		if (Slot.Quantity > 0)
		{
			Slot.RemainingAmount += ItemData->MaxRemainingAmount;
		}
	}

	if (Slot.Quantity <= 0)
	{
		Slot.Clear();
	}

	NotifyInventoryChanged();
	return true;
}
