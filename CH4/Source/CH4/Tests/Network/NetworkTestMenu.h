#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "NetworkTestMenu.generated.h"

class UButton;
class UTextBlock;
class UVerticalBox;
class UNetworkTestSessionSubsystem;

UCLASS()
class CH4_API UNetworkTestSessionEntry : public UUserWidget
{
	GENERATED_BODY()

public:
	void Configure(UNetworkTestSessionSubsystem* InSessions, int32 InResultIndex);

protected:
	virtual void NativeOnInitialized() override;

private:
	UFUNCTION()
	void Join();

	UPROPERTY()
	TObjectPtr<UNetworkTestSessionSubsystem> Sessions;

	UPROPERTY()
	TObjectPtr<UTextBlock> Label;

	int32 ResultIndex = INDEX_NONE;
};

// WBP_NetworkTestMenu inherits this small runtime-built test UI.
UCLASS()
class CH4_API UNetworkTestMenu : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UFUNCTION()
	void Host();
	UFUNCTION()
	void HostGameplay();
	UFUNCTION()
	void HostShowcase();

	UFUNCTION()
	void Find();

	UFUNCTION()
	void Leave();

	UFUNCTION()
	void Refresh();

	UPROPERTY()
	TObjectPtr<UNetworkTestSessionSubsystem> Sessions;

	UPROPERTY()
	TObjectPtr<UButton> HostButton;
	UPROPERTY()
	TObjectPtr<UButton> GameplayHostButton;
	UPROPERTY()
	TObjectPtr<UButton> ShowcaseHostButton;

	UPROPERTY()
	TObjectPtr<UButton> FindButton;

	UPROPERTY()
	TObjectPtr<UButton> LeaveButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> StatusLabel;

	UPROPERTY()
	TObjectPtr<UVerticalBox> Results;
};

UCLASS()
class CH4_API ANetworkTestMenuPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ANetworkTestMenuPlayerController();

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY()
	TSubclassOf<UNetworkTestMenu> MenuClass;

	UPROPERTY()
	TObjectPtr<UNetworkTestMenu> Menu;
};

UCLASS()
class CH4_API ANetworkTestMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ANetworkTestMenuGameMode();
};
