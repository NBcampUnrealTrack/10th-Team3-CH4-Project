// Fill out your copyright notice in the Description page of Project Settings.
#include "SOHUDWidget.h"
#include "GameFramework/Pawn.h"
#include "../SOInventory/SOBackpack.h"
#include "../SOInventory/SOInventoryComponent.h"

void USOHUDWidget::BindPawn(APawn* Pawn)
{
	UnbindInventory();

	if (IsValid(Pawn))
	{
		PlayerInventory = Pawn->FindComponentByClass<USOInventoryComponent>();
	}

	if (USOInventoryComponent* Inventory = PlayerInventory.Get())
	{
		Inventory->OnInventorySlotsChanged.AddDynamic(
			this,
			&USOHUDWidget::RefreshInventory
		);
	}

	RefreshInventory();
}

void USOHUDWidget::SetStamina(float Current, float EffectiveMax, float BaseMax)
{
	const float MaxFraction = BaseMax > 0.f ? FMath:: Clamp(EffectiveMax / BaseMax, 0.f, 1.f) : 0.f;
	const float CurrentFraction = BaseMax > 0.f ? FMath::Clamp(Current / BaseMax, 0.f, MaxFraction) : 0.f;

	ApplyStamina(CurrentFraction, MaxFraction);
}

void USOHUDWidget::NativeDestruct()
{
	UnbindInventory();
	Super::NativeDestruct();
}

void USOHUDWidget::RefreshInventory()
{
	USOInventoryComponent* Inventory = PlayerInventory.Get();
	ASOBackpack* Backpack = Inventory ? Inventory->GetEquippedBackpack() : nullptr;
	USOInventoryComponent* NewBackpackInventory = IsValid(Backpack) ? Backpack->GetInventoryComponent() : nullptr;

	if (BackpackInventory.Get() != NewBackpackInventory)
	{
		if (USOInventoryComponent* Previous = BackpackInventory.Get())
		{
			Previous->OnInventorySlotsChanged.RemoveDynamic(
				this,
				&USOHUDWidget::RefreshInventory
			);
		}

		BackpackInventory = NewBackpackInventory;

		if (NewBackpackInventory)
		{
			NewBackpackInventory->OnInventorySlotsChanged.AddUniqueDynamic(
				this,
				&USOHUDWidget::RefreshInventory
			);
		}
	}

	SetBackpackVisible(IsValid(Backpack));
	RefreshSlot(Inventory, false, 2);
	RefreshSlot(NewBackpackInventory, true, 4);
}

void USOHUDWidget::RefreshSlot(USOInventoryComponent* Inventory, bool bBackpack, int32 SlotCount)
{
	for (int32 Index = 0; Index < SlotCount; ++Index)
	{
		const FInventorySlot* InventorySlot = Inventory ? Inventory->GetSlot(Index) : nullptr;
		if (!InventorySlot || InventorySlot->IsEmpty())
		{
			SetSlot(bBackpack, Index, NAME_None, nullptr, 0);
			continue;
		}

		const FSOItemData* Data = Inventory->FindItemData(InventorySlot->ItemID);
		SetSlot(bBackpack, Index, InventorySlot->ItemID, Data ? Data->Icon.Get() : nullptr, InventorySlot->Quantity);
	}
}

void USOHUDWidget::UnbindInventory()
{
	if (USOInventoryComponent* Inventory = PlayerInventory.Get())
	{
		Inventory->OnInventorySlotsChanged.RemoveDynamic(
			this,
			&USOHUDWidget::RefreshInventory
		);
	}

	if (USOInventoryComponent* Inventory = BackpackInventory.Get())
	{
		Inventory->OnInventorySlotsChanged.RemoveDynamic(
			this,
			&USOHUDWidget::RefreshInventory
		);
	}

	PlayerInventory.Reset();
	BackpackInventory.Reset();
}
