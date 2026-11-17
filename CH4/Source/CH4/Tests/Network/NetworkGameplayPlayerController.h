#pragma once

#include "CoreMinimal.h"
#include "NetworkTestPlayerController.h"
#include "SOMaterial/SOMaterialInteractionComponent.h"
#include "NetworkGameplayPlayerController.generated.h"

class USOInventoryComponent;
class USOHUDWidget;

// Test-only input adapter. Gameplay authority remains in the existing components.
UCLASS(NotBlueprintable)
class CH4_API ANetworkGameplayPlayerController : public ANetworkTestPlayerController
{
	GENERATED_BODY()

public:
	ANetworkGameplayPlayerController();
	UFUNCTION(Exec)
	void NetGameplayAction(FName Action);
	UFUNCTION(Exec)
	void NetInventoryMove(int32 Source, int32 Target);
	UFUNCTION(Exec)
	void NetInventoryDrop(int32 Source);
	UFUNCTION(Exec)
	void NetGameplaySnapshot();
	TArray<FString> DescribeGameplay() const;

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool CanRequestGameplay() const;
	USOInventoryComponent* GetInventory() const;
	USOInventoryComponent* ResolveSlot(int32 FlatIndex, int32& OutIndex) const;
	void Pickup();
	void Equip();
	void GrabRelease();
	void Support();
	void BeginJoinHold();
	void CancelJoinHold();
	void SelectSlot(int32 Index);
	void MoveSelected();
	void DropSelected();
	void RefreshBindings();
	void RunSmoke();
	void RunJoinSmoke();
	void PollGameplay();
	UFUNCTION()
	void OnJoinRejected(EJoinRejectReason Reason);
	UPROPERTY()
	TSubclassOf<USOHUDWidget> GameplayHUDClass;
	UPROPERTY()
	TObjectPtr<USOHUDWidget> GameplayHUD;
	TWeakObjectPtr<APawn> BoundPawn;
	TWeakObjectPtr<USOMaterialInteractionComponent> Interaction;
	FString LastGameplayAction = TEXT("No request yet");
	FString LastSnapshot;
	FTimerHandle GameplayTimer;
	int32 SelectedSlot = 0;
	int32 MoveSource = INDEX_NONE;
	int32 SmokeStage = 0;
	bool bSmokePositioned = false;
	bool bJoinHeld = false;
	bool bCompleteSent = false;
};

UCLASS(NotBlueprintable)
class CH4_API ANetworkGameplayHUD : public ANetworkTestHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
