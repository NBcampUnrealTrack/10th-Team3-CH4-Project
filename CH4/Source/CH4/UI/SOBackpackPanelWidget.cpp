#include "SOBackpackPanelWidget.h"

#include "SOItemSlotWidget.h"
#include "Animation/WidgetAnimation.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Engine/Texture2D.h"
#include "../SOInventory/SOInventoryComponent.h"
#include "../SOInventory/SOInventoryTypes.h"

void USOBackpackPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!FallbackItemIcon)
	{
		FallbackItemIcon = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	}

	// 닫힌 상태로 시작. 패널 바깥(어둡게 칠한 영역)은 클릭을 막지 않는다
	SetVisibility(ESlateVisibility::Collapsed);
}

void USOBackpackPanelWidget::NativeDestruct()
{
	UnbindInventory();
	Super::NativeDestruct();
}

void USOBackpackPanelWidget::SetInventory(USOInventoryComponent* InInventory, const FText& InTitle, const FText& InOwnerName)
{
	if (TXT_Title)
	{
		TXT_Title->SetText(InTitle);
	}
	if (TXT_Owner)
	{
		TXT_Owner->SetText(InOwnerName);
	}

	if (Inventory.Get() != InInventory)
	{
		UnbindInventory();
		Inventory = InInventory;
		if (InInventory)
		{
			InInventory->OnInventorySlotsChanged.AddUniqueDynamic(this, &USOBackpackPanelWidget::Refresh);
		}
	}

	Refresh();
}

void USOBackpackPanelWidget::SetPanelOpen(bool bOpen)
{
	if (bPanelOpen == bOpen)
	{
		return;
	}
	bPanelOpen = bOpen;

	SetVisibility(bOpen ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

	if (bOpen)
	{
		Refresh();
		if (Open)
		{
			PlayAnimation(Open);
		}
	}
}

void USOBackpackPanelWidget::UnbindInventory()
{
	if (USOInventoryComponent* Previous = Inventory.Get())
	{
		Previous->OnInventorySlotsChanged.RemoveDynamic(this, &USOBackpackPanelWidget::Refresh);
	}
	Inventory.Reset();
}

void USOBackpackPanelWidget::Refresh()
{
	if (!SlotGrid)
	{
		return;
	}

	USOInventoryComponent* Inv = Inventory.Get();
	const int32 SlotCount = Inv ? Inv->GetInventorySlots().Num() : 0;

	// 칸 수가 바뀌었으면 슬롯 위젯을 다시 만든다 (배낭마다 칸 수가 다를 수 있음)
	if (SlotWidgets.Num() != SlotCount)
	{
		SlotGrid->ClearChildren();
		SlotWidgets.Reset();

		if (SlotWidgetClass)
		{
			for (int32 Index = 0; Index < SlotCount; ++Index)
			{
				USOItemSlotWidget* SlotWidget = CreateWidget<USOItemSlotWidget>(GetOwningPlayer(), SlotWidgetClass);
				if (!SlotWidget)
				{
					continue;
				}
				const int32 ColumnCount = FMath::Max(1, Columns);
				SlotGrid->AddChildToUniformGrid(SlotWidget, Index / ColumnCount, Index % ColumnCount);
				SlotWidgets.Add(SlotWidget);
			}
		}
	}

	int32 UsedCount = 0;
	for (int32 Index = 0; Index < SlotWidgets.Num(); ++Index)
	{
		USOItemSlotWidget* SlotWidget = SlotWidgets[Index];
		if (!SlotWidget)
		{
			continue;
		}

		const FInventorySlot* InvSlot = Inv ? Inv->GetSlot(Index) : nullptr;
		const FSOItemData* ItemData = (InvSlot && !InvSlot->IsEmpty()) ? Inv->FindItemData(InvSlot->ItemID) : nullptr;
		if (InvSlot && !InvSlot->IsEmpty())
		{
			++UsedCount;
		}

		SlotWidget->SetSlotSource(Inv, Index);
		SlotWidget->ApplySlotContent(InvSlot, ItemData, FallbackItemIcon);
	}

	if (TXT_Capacity)
	{
		TXT_Capacity->SetText(FText::Format(NSLOCTEXT("SOBackpack", "Capacity", "{0} / {1}"),
			FText::AsNumber(UsedCount), FText::AsNumber(SlotCount)));
	}
}
