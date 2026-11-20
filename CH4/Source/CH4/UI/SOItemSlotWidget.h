// ============================================================================
// SOItemSlotWidget.h
//
// [역할]
//   인벤토리 슬롯 하나(WBP_SOItemSlot)의 C++ 베이스. 마우스로 슬롯을 끌어 다른 슬롯에 놓으면
//   서버 RPC(Server_BeginDrag / Server_EndDrag / Server_CancelDrag)로 아이템을 옮긴다.
//
// [연결된 곳]
//   - USOHUDWidget::RefreshSlot : 슬롯마다 SetSlotSource(인벤토리, 칸 번호)를 호출
//   - USOInventoryComponent     : 실제 이동·잠금·검증은 서버가 한다 (UI는 요청만)
//
// [에디터 설정]
//   WBP_SOItemSlot > Class Settings > Parent Class = SOItemSlotWidget
//
// [네트워크]
//   RPC는 항상 "내 캐릭터의" 인벤토리 컴포넌트로 보낸다 (클라이언트가 소유한 액터만 Server RPC 가능).
//   배낭 인벤토리는 Source/Target 인자로 넘긴다.
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/DragDropOperation.h"
#include "SOItemSlotWidget.generated.h"

class USOInventoryComponent;

// 끌고 있는 슬롯 정보. 놓을 곳이 없으면 DragCancelled에서 잠금을 푼다
UCLASS()
class CH4_API USOSlotDragOperation : public UDragDropOperation
{
	GENERATED_BODY()

public:
	TWeakObjectPtr<USOInventoryComponent> SourceInventory;
	int32 SourceSlot = INDEX_NONE;

	// RPC를 보낼 내 캐릭터의 인벤토리
	TWeakObjectPtr<USOInventoryComponent> RequesterInventory;

	// 슬롯 위에 놓아 처리가 끝났는지 (끝났으면 취소 RPC를 보내지 않는다)
	bool bHandled = false;

	// 끌기 시작한 슬롯 (끄는 동안 흐리게 표시했다가 끝나면 되돌린다)
	TWeakObjectPtr<class USOItemSlotWidget> SourceWidget;

	virtual void Drop_Implementation(const FPointerEvent& PointerEvent) override;
	virtual void DragCancelled_Implementation(const FPointerEvent& PointerEvent) override;
};

UCLASS(Blueprintable)
class CH4_API USOItemSlotWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 이 슬롯이 어느 인벤토리의 몇 번 칸인지. HUD가 갱신할 때마다 호출
	UFUNCTION(BlueprintCallable, Category = "SO|Slot")
	void SetSlotSource(USOInventoryComponent* InInventory, int32 InSlotIndex);

	UFUNCTION(BlueprintPure, Category = "SO|Slot")
	USOInventoryComponent* GetSlotInventory() const { return Inventory.Get(); }

	UFUNCTION(BlueprintPure, Category = "SO|Slot")
	int32 GetSlotIndex() const { return SlotIndex; }

	// 칸 내용을 C++에서 직접 그린다 (IMG_Icon, TXT_Name, TXT_Quantity, PB_Remaining).
	// InvSlot이 없거나 비어 있으면 빈 칸으로 표시. 아이콘이 없으면 FallbackIcon 사용
	void ApplySlotContent(const struct FInventorySlot* InvSlot, const struct FSOItemData* ItemData, class UTexture2D* FallbackIcon);

	// 아이템 이름(TXT_Name)을 보일지. 배낭 패널만 켜고, 손 슬롯 바는 아이콘만 보인다
	void SetShowItemName(bool bShow) { bShowItemName = bShow; }

protected:
	bool bShowItemName = false;

	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnDragDetected(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent, UDragDropOperation*& OutOperation) override;
	virtual bool NativeOnDrop(const FGeometry& InGeometry, const FDragDropEvent& InDragDropEvent, UDragDropOperation* InOperation) override;

	// 끄는 동안 커서를 따라다니는 슬롯 복사본의 불투명도
	UPROPERTY(EditDefaultsOnly, Category = "SO|Slot", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DragVisualOpacity = 0.85f;

	// 끄는 동안 원래 칸의 불투명도
	UPROPERTY(EditDefaultsOnly, Category = "SO|Slot", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DraggingSourceOpacity = 0.35f;

public:
	// 끌기가 끝났을 때(놓기·취소) 원래 칸 불투명도를 되돌린다
	void EndDragVisual();

private:
	// 이 슬롯의 아이콘·이름·개수·남은 양을 복사한 위젯을 만든다 (커서에 붙일 용도)
	UUserWidget* CreateDragVisual() const;

	// 커서용 복사본이면 클릭을 받지 않는다
	bool bIsDragVisual = false;

	USOInventoryComponent* GetRequesterInventory() const;

	TWeakObjectPtr<USOInventoryComponent> Inventory;
	int32 SlotIndex = INDEX_NONE;
};
