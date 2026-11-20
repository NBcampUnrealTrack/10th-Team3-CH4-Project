#include "SOBackpackPanelWidget.h"

#include "SOItemSlotWidget.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Engine/Texture2D.h"
#include "../SOInventory/SOInventoryComponent.h"
#include "../SOInventory/SOInventoryTypes.h"
#include "UObject/ConstructorHelpers.h"

USOBackpackPanelWidget::USOBackpackPanelWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 아이콘 없는 아이템용 대체 아이콘 (HUD와 같은 T_Icon_ItemUnknown)
	static ConstructorHelpers::FObjectFinder<UTexture2D> UnknownIcon(
		TEXT("/Game/Stick_On/UI/Icons/T_Icon_ItemUnknown.T_Icon_ItemUnknown"));
	if (UnknownIcon.Succeeded())
	{
		FallbackItemIcon = UnknownIcon.Object;
	}
}

void USOBackpackPanelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// 닫힌 상태로 시작. 패널 바깥(어둡게 칠한 영역)은 클릭을 막지 않는다
	SetVisibility(ESlateVisibility::Collapsed);

	// 패널 전체를 ScaleBox로 감싼다. 렌더 변환으로 키우면 글자·아이콘이 흐려지지만,
	// ScaleBox는 레이아웃 자체를 키워서 큰 해상도로 다시 그리므로 선명하다
	if (WidgetTree && WidgetTree->RootWidget && !PanelScaleBox)
	{
		UWidget* OldRoot = WidgetTree->RootWidget;
		PanelScaleBox = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("PanelScaleBox"));
		PanelScaleBox->SetStretch(EStretch::UserSpecified);
		PanelScaleBox->SetUserSpecifiedScale(PanelScale);
		WidgetTree->RootWidget = PanelScaleBox;
		if (UScaleBoxSlot* BoxSlot = Cast<UScaleBoxSlot>(PanelScaleBox->AddChild(OldRoot)))
		{
			// 화면을 꽉 채우던 원래 루트가 그대로 화면을 채우게 (크기는 화면 / 배율로 배치된 뒤 배율만큼 커짐)
			BoxSlot->SetHorizontalAlignment(HAlign_Fill);
			BoxSlot->SetVerticalAlignment(VAlign_Fill);
		}
	}
}

void USOBackpackPanelWidget::SetPanelScale(float InScale)
{
	PanelScale = FMath::Max(InScale, 0.1f);
	if (PanelScaleBox)
	{
		PanelScaleBox->SetUserSpecifiedScale(PanelScale);
	}
}

void USOBackpackPanelWidget::NativeDestruct()
{
	UnbindInventory();
	Super::NativeDestruct();
}

void USOBackpackPanelWidget::SetInventory(USOInventoryComponent* InInventory, const FText& InTitle, const FText& InOwnerName)
{
	// 제목·주인 이름은 쓰지 않는다 (배낭 아이콘과 칸 수만 보여 준다). InTitle·InOwnerName은 호환용으로만 남김
	for (UTextBlock* Text : { TXT_Title.Get(), TXT_Owner.Get() })
	{
		if (Text)
		{
			Text->SetVisibility(ESlateVisibility::Collapsed);
		}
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
				SlotWidget->SetShowItemName(true); // 배낭에서는 아이템 이름(한글)도 보인다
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
