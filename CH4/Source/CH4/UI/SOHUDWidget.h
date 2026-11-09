// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOHUDWidget.generated.h"


class UTexture2D;
class USOInventoryComponent;
/**
 * 
 */
UCLASS(Abstract, Blueprintable)
class CH4_API USOHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "SO|HUD")
	void BindPawn(APawn* Pawn);

	UFUNCTION(BlueprintCallable, Category = "SO|HUD")
	void SetStamina(float Current, float EffectiveMax,float BaseMax);
	
	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable, Category = "SO|HUD")
	void SetInteractionPrompt(const FText& Prompt);

	UFUNCTION(BlueprintImplementableEvent, BlueprintCallable, Category = "SO|HUD")
	void SetHazardWarnings(bool bWaveActive, bool bGusActive);

protected:
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void ApplyStamina(float CurrentFraction, float MaxFraction);

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void SetBackpackVisible(bool bVisible);

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void SetSlot(bool bBackpack, int32 Index, FName ItemID, UTexture2D* Icon, int32 Quantity);

private:
	UFUNCTION()
	void RefreshInventory();

	void RefreshSlot(USOInventoryComponent* Inventory, bool bBackpack, int32 SlotCount);

	void UnbindInventory();

	TWeakObjectPtr<USOInventoryComponent> PlayerInventory;
	TWeakObjectPtr<USOInventoryComponent> BackpackInventory;


};
