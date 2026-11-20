#include "SOItemSlotWidget.h"

#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Pawn.h"
#include "InputCoreTypes.h"
#include "../SOInventory/SOInventoryComponent.h"
#include "../SOInventory/SOInventoryTypes.h"

void USOSlotDragOperation::DragCancelled_Implementation(const FPointerEvent& PointerEvent)
{
	Super::DragCancelled_Implementation(PointerEvent);

	if (USOItemSlotWidget* Source = SourceWidget.Get())
	{
		Source->EndDragVisual();
	}

	// 슬롯이 아닌 곳에 놓음 → 서버 잠금만 풀고 아이템은 그대로
	if (!bHandled)
	{
		if (USOInventoryComponent* Requester = RequesterInventory.Get())
		{
			Requester->Server_CancelDrag(SourceInventory.Get(), SourceSlot);
		}
	}
}

void USOSlotDragOperation::Drop_Implementation(const FPointerEvent& PointerEvent)
{
	Super::Drop_Implementation(PointerEvent);

	if (USOItemSlotWidget* Source = SourceWidget.Get())
	{
		Source->EndDragVisual();
	}
}

void USOItemSlotWidget::EndDragVisual()
{
	SetRenderOpacity(1.f);
}

UUserWidget* USOItemSlotWidget::CreateDragVisual() const
{
	// 같은 WBP(WBP_SOItemSlot)를 하나 더 만들어 지금 보이는 내용을 그대로 복사한다
	USOItemSlotWidget* Visual = CreateWidget<USOItemSlotWidget>(GetOwningPlayer(), GetClass());
	if (!Visual)
	{
		return nullptr;
	}
	Visual->bIsDragVisual = true;
	Visual->SetRenderOpacity(DragVisualOpacity);

	// 위젯 트리를 만들기 위해 한 번 TakeWidget (이후 GetWidgetFromName 가능)
	Visual->TakeWidget();

	if (const UImage* SrcIcon = Cast<UImage>(GetWidgetFromName(TEXT("IMG_Icon"))))
	{
		if (UImage* DstIcon = Cast<UImage>(Visual->GetWidgetFromName(TEXT("IMG_Icon"))))
		{
			DstIcon->SetBrush(SrcIcon->GetBrush());
			DstIcon->SetVisibility(SrcIcon->GetVisibility());
		}
	}

	for (const TCHAR* TextName : { TEXT("TXT_Name"), TEXT("TXT_Quantity") })
	{
		const UTextBlock* Src = Cast<UTextBlock>(GetWidgetFromName(TextName));
		UTextBlock* Dst = Cast<UTextBlock>(Visual->GetWidgetFromName(TextName));
		if (Src && Dst)
		{
			Dst->SetText(Src->GetText());
			Dst->SetVisibility(Src->GetVisibility());
		}
	}

	const UProgressBar* SrcBar = Cast<UProgressBar>(GetWidgetFromName(TEXT("PB_Remaining")));
	UProgressBar* DstBar = Cast<UProgressBar>(Visual->GetWidgetFromName(TEXT("PB_Remaining")));
	if (SrcBar && DstBar)
	{
		DstBar->SetPercent(SrcBar->GetPercent());
		DstBar->SetVisibility(SrcBar->GetVisibility());
	}

	return Visual;
}

void USOItemSlotWidget::ApplySlotContent(const FInventorySlot* InvSlot, const FSOItemData* ItemData, UTexture2D* FallbackIcon)
{
	const bool bHasItem = InvSlot && !InvSlot->IsEmpty();

	if (UImage* Icon = Cast<UImage>(GetWidgetFromName(TEXT("IMG_Icon"))))
	{
		UTexture2D* Texture = (bHasItem && ItemData && ItemData->Icon) ? ItemData->Icon.Get() : FallbackIcon;
		if (bHasItem && Texture)
		{
			Icon->SetBrushFromTexture(Texture);
			Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			Icon->SetVisibility(ESlateVisibility::Hidden);
		}
	}

	// 아이템 이름은 배낭 패널에서만 보인다 (손 슬롯 바는 아이콘만)
	if (UTextBlock* NameText = Cast<UTextBlock>(GetWidgetFromName(TEXT("TXT_Name"))))
	{
		const bool bShowName = bShowItemName && bHasItem;
		NameText->SetText(!bShowName ? FText::GetEmpty()
			: (ItemData && !ItemData->DisplayName.IsEmpty()) ? ItemData->DisplayName : FText::FromName(InvSlot->ItemID));
		NameText->SetVisibility(bShowName ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (UTextBlock* QuantityText = Cast<UTextBlock>(GetWidgetFromName(TEXT("TXT_Quantity"))))
	{
		// 1개면 숫자를 숨긴다
		QuantityText->SetText((bHasItem && InvSlot->Quantity > 1)
			? FText::Format(NSLOCTEXT("SOSlot", "Quantity", "x{0}"), FText::AsNumber(InvSlot->Quantity))
			: FText::GetEmpty());
	}

	if (UProgressBar* RemainingBar = Cast<UProgressBar>(GetWidgetFromName(TEXT("PB_Remaining"))))
	{
		if (bHasItem && ItemData && ItemData->bConsumeRemaining && ItemData->MaxRemainingAmount > 0)
		{
			RemainingBar->SetPercent(FMath::Clamp(static_cast<float>(InvSlot->RemainingAmount) / ItemData->MaxRemainingAmount, 0.f, 1.f));
			RemainingBar->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			RemainingBar->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}

void USOItemSlotWidget::SetSlotSource(USOInventoryComponent* InInventory, int32 InSlotIndex)
{
	Inventory = InInventory;
	SlotIndex = InSlotIndex;
}

void USOItemSlotWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// UserWidget 기본값(SelfHitTestInvisible)이면 슬롯 자체가 클릭·드롭을 받지 못한다.
	// 커서에 붙은 복사본은 아래 슬롯 판정을 가리지 않게 클릭을 받지 않는다
	SetVisibility(bIsDragVisual ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Visible);
}

USOInventoryComponent* USOItemSlotWidget::GetRequesterInventory() const
{
	const APawn* Pawn = GetOwningPlayerPawn();
	return Pawn ? Pawn->FindComponentByClass<USOInventoryComponent>() : nullptr;
}

FReply USOItemSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const USOInventoryComponent* Inv = Inventory.Get();
		const FInventorySlot* InvSlot = Inv ? Inv->GetSlot(SlotIndex) : nullptr;

		if (InvSlot && !InvSlot->IsEmpty())
		{
			// 마우스를 조금 움직이면 NativeOnDragDetected가 호출된다
			return FReply::Handled().DetectDrag(TakeWidget(), EKeys::LeftMouseButton);
		}
		// 빈 슬롯 클릭도 게임(등반·분사)으로 넘기지 않는다
		return FReply::Handled();
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

void USOItemSlotWidget::NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation)
{
	USOInventoryComponent* Inv = Inventory.Get();
	USOInventoryComponent* Requester = GetRequesterInventory();
	const FInventorySlot* InvSlot = Inv ? Inv->GetSlot(SlotIndex) : nullptr;
	if (!Inv || !Requester || !InvSlot || InvSlot->IsEmpty())
	{
		return;
	}

	USOSlotDragOperation* Operation = NewObject<USOSlotDragOperation>(this);
	Operation->SourceInventory = Inv;
	Operation->SourceSlot = SlotIndex;
	Operation->RequesterInventory = Requester;
	Operation->Pivot = EDragPivot::CenterCenter;

	// 커서에 슬롯 복사본(아이콘·이름·개수)을 붙이고, 원래 칸은 흐리게 한다
	Operation->DefaultDragVisual = CreateDragVisual();
	Operation->SourceWidget = this;
	SetRenderOpacity(DraggingSourceOpacity);

	// 서버에 슬롯 잠금 요청. 같은 액터 채널의 Reliable RPC라 EndDrag/CancelDrag보다 먼저 처리된다
	Requester->Server_BeginDrag(Inv, SlotIndex);

	OutOperation = Operation;
}

bool USOItemSlotWidget::NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation)
{
	USOSlotDragOperation* Operation = Cast<USOSlotDragOperation>(InOperation);
	USOInventoryComponent* Target = Inventory.Get();
	if (!Operation || !Target)
	{
		return Super::NativeOnDrop(InGeometry, InDragDropEvent, InOperation);
	}

	if (USOInventoryComponent* Requester = Operation->RequesterInventory.Get())
	{
		// 같은 칸에 놓으면 서버가 잠금만 푼다
		Requester->Server_EndDrag(Operation->SourceInventory.Get(), Operation->SourceSlot, Target, SlotIndex);
	}

	Operation->bHandled = true;
	return true;
}
