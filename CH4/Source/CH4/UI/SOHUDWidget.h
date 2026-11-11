// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOMaterial/SOMaterialInteractionComponent.h"
#include "SOHUDWidget.generated.h"


class UTexture2D;
class USOInventoryComponent;
class ASOWaveDirector;
class ASOWindDirector;
/**
 * 인게임 HUD 베이스. ASOPlayerController가 로컬 플레이어에게만 생성하고 BindPawn을 호출함.
 * C++이 상태를 읽어 아래 BlueprintImplementableEvent로 넘기므로 WBP는 표시만 구현하면 됨.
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

	UFUNCTION(BlueprintPure, Category = "SO|HUD")
	static FText GetJoinRejectText(EJoinRejectReason Reason);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void ApplyStamina(float CurrentFraction, float MaxFraction);

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void SetBackpackVisible(bool bVisible);

	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD")
	void SetSlot(bool bBackpack, int32 Index, FName ItemID, UTexture2D* Icon, int32 Quantity);

	// 판자 지지 상태. bReachWarning은 지지 중 너무 멀어질 때 true
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnSupportStateUpdated(bool bSupporting, bool bReachWarning);

	// 판자 위에 사람이 있어 지지를 풀 수 없을 때 1회
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnSupportBlockedByRider();

	// 접합 홀드 진행도 (0~1). 접합이 끝나거나 취소되면 bJoining=false
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnJoinProgressUpdated(bool bJoining, float Progress);

	// 접합 실패 1회. Message는 GetJoinRejectText 결과
	UFUNCTION(BlueprintImplementableEvent, Category = "SO|HUD|Material")
	void OnJoinRejectedNotice(EJoinRejectReason Reason, const FText& Message);

	// 키 안내는 SOPlayerCharacter의 입력 배치(E 토글, R 지지, Alt 회전)와 맞춰야 한다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText CarryPromptText = NSLOCTEXT("SOHUD", "CarryPrompt", "E 놓기 · R 지지 · 휠 거리 · Alt+마우스 기울이기");

	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText JoinPromptText = NSLOCTEXT("SOHUD", "JoinPrompt", "접합 중... E를 계속 누르세요");

	// 지지 중일 때 프롬프트. 비워 두면 표시하지 않는다
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText SupportPromptText = NSLOCTEXT("SOHUD", "SupportPrompt", "지지 중 · E 길게 접합 · R 다시 들기");

	// 본드건 장착 중 (분사 전)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondEquippedPromptText = NSLOCTEXT("SOHUD", "BondEquippedPrompt", "좌클릭 길게: 판자와 벽·바닥이 만나는 곳에 폼 · 같은 슬롯 키로 해제");

	// 본드를 뿌리는데 접합할 이음새가 아닐 때
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondNoTargetPromptText = NSLOCTEXT("SOHUD", "BondNoTargetPrompt", "판자와 벽·바닥이 만나는 곳을 조준하세요");

	// 이음새에 본드를 뿌리는 중
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText BondSprayingPromptText = NSLOCTEXT("SOHUD", "BondSprayingPrompt", "본드 뿌리는 중...");

	// 지지 중 판자에서 너무 멀어졌을 때 프롬프트 (SupportPromptText 대신 표시)
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Prompt")
	FText SupportReachWarningPromptText = NSLOCTEXT("SOHUD", "SupportReachWarningPrompt", "판자에서 너무 멀어요! 가까이 가세요");

	// 돌풍 경고에 돌풍 진행 중 상태도 포함할지
	UPROPERTY(EditDefaultsOnly, Category = "SO|HUD|Hazard")
	bool bGustWarningIncludesActiveGust = true;

private:
	UFUNCTION()
	void RefreshInventory();

	void RefreshSlot(USOInventoryComponent* Inventory, bool bBackpack, int32 SlotCount);

	void UnbindInventory();

	void BindMaterialInteraction(APawn* Pawn);
	void UnbindMaterialInteraction();

	UFUNCTION()
	void NativeOnSupportChanged(bool bIsSupporting);

	UFUNCTION()
	void NativeOnSupportReachWarningChanged(bool bWarningActive);

	UFUNCTION()
	void NativeOnSupportBlockedByRider();

	UFUNCTION()
	void NativeOnJoinRejected(EJoinRejectReason Reason);

	void PushSupportState();
	void ResetCachedState();

	void UpdateStamina();
	void UpdateHazards();
	void UpdateJoinAndPrompt();

	TWeakObjectPtr<USOInventoryComponent> PlayerInventory;
	TWeakObjectPtr<USOInventoryComponent> BackpackInventory;
	TWeakObjectPtr<USOMaterialInteractionComponent> MaterialInteraction;
	TWeakObjectPtr<class USOBondGunComponent> BondGun;

	TWeakObjectPtr<ASOWaveDirector> WaveDirector;
	TWeakObjectPtr<ASOWindDirector> WindDirector;
	float DirectorSearchCooldown = 0.f;

	// 값이 바뀔 때만 BP 이벤트 호출
	float LastStaminaCurrent = -1.f;
	float LastStaminaEffectiveMax = -1.f;
	bool bHasHazardState = false;
	bool bLastWaveWarning = false;
	bool bLastGustWarning = false;
	bool bLastJoining = false;
	float LastJoinProgress = -1.f;
	FString LastPrompt;
	bool bHasPrompt = false;
};
