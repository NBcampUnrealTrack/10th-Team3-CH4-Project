// ============================================================================
// SOBackpackPanelWidget.h
//
// [역할]
//   배낭 전용 패널(WBP_SOBackpackPanel)의 C++ 베이스. 인벤토리 하나를 받아
//   SlotGrid에 슬롯 위젯(WBP_SOItemSlot)을 칸 수만큼 만들어 채우고, 바뀔 때마다 다시 그린다.
//   슬롯 드래그는 USOItemSlotWidget이 처리한다.
//
// [연결된 곳]
//   - USOHUDWidget : Tab으로 열고 닫을 때 이 패널을 만들고 SetInventory / SetPanelOpen 호출
//   - 나중에 팀원 배낭(E)을 열 때도 같은 패널에 팀원 배낭 인벤토리를 넣으면 된다
//
// [WBP에서 반드시 있어야 하는 위젯] (이름 그대로)
//   SlotGrid (UniformGridPanel, 필수) / TXT_Title, TXT_Owner, TXT_Capacity, TXT_Hint (TextBlock, 선택)
//   애니메이션 "Open" (선택) : 열릴 때 재생
//
// [에디터에서 조절]
//   WBP_SOBackpackPanel > Class Defaults > SO|Backpack
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOBackpackPanelWidget.generated.h"

class UTextBlock;
class UTexture2D;
class UUniformGridPanel;
class UWidgetAnimation;
class USOInventoryComponent;
class USOItemSlotWidget;

UCLASS(Abstract, Blueprintable)
class CH4_API USOBackpackPanelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USOBackpackPanelWidget(const FObjectInitializer& ObjectInitializer);

	// 보여 줄 인벤토리. nullptr이면 칸을 모두 비운다
	UFUNCTION(BlueprintCallable, Category = "SO|Backpack")
	void SetInventory(USOInventoryComponent* InInventory, const FText& InTitle, const FText& InOwnerName);

	// 열기/닫기. 열 때 Open 애니메이션 재생
	UFUNCTION(BlueprintCallable, Category = "SO|Backpack")
	void SetPanelOpen(bool bOpen);

	UFUNCTION(BlueprintPure, Category = "SO|Backpack")
	bool IsPanelOpen() const { return bPanelOpen; }

	UFUNCTION(BlueprintPure, Category = "SO|Backpack")
	USOInventoryComponent* GetInventory() const { return Inventory.Get(); }

	// 패널 크기 배율. ScaleBox로 레이아웃을 키워서 글자·아이콘이 흐려지지 않는다
	void SetPanelScale(float InScale);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UUniformGridPanel> SlotGrid;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TXT_Title;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TXT_Owner;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TXT_Capacity;

	UPROPERTY(Transient, meta = (BindWidgetAnimOptional))
	TObjectPtr<UWidgetAnimation> Open;

	// 원래 루트를 감싸는 ScaleBox (NativeOnInitialized에서 만든다)
	UPROPERTY(Transient)
	TObjectPtr<class UScaleBox> PanelScaleBox;

	float PanelScale = 1.f;

	// 칸마다 만들 슬롯 위젯 (WBP_SOItemSlot, 부모가 SOItemSlotWidget이어야 함)
	UPROPERTY(EditDefaultsOnly, Category = "SO|Backpack")
	TSubclassOf<USOItemSlotWidget> SlotWidgetClass;

	// 한 줄에 놓을 칸 수
	UPROPERTY(EditDefaultsOnly, Category = "SO|Backpack", meta = (ClampMin = "1"))
	int32 Columns = 2;

	// DT_Item에 아이콘이 없을 때 대신 보여 줄 아이콘 (기본값 T_Icon_ItemUnknown)
	UPROPERTY(EditDefaultsOnly, Category = "SO|Backpack")
	TObjectPtr<UTexture2D> FallbackItemIcon;

private:
	UFUNCTION()
	void Refresh();

	void UnbindInventory();

	TWeakObjectPtr<USOInventoryComponent> Inventory;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USOItemSlotWidget>> SlotWidgets;

	bool bPanelOpen = false;
};
