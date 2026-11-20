#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameMode/SOGameMode.h"
#include "GameMode/SOMatchPlayerState.h"
#include "NetworkGameplayPlayerController.h"
#include "NetworkShowcase.generated.h"

class UTextBlock;
class UBorder;
class UButton;
class ASORooftopFlare;

USTRUCT()
struct FShowcaseFixture
{
	GENERATED_BODY()
	UPROPERTY() TSubclassOf<AActor> ActorClass;
	UPROPERTY() FTransform Transform;
	UPROPERTY() TArray<FName> Tags;
};

// Only the showcase uses this reset adapter; stamina rules remain in SOPlayerState.
UCLASS()
class CH4_API ANetworkShowcasePlayerState : public ASOMatchPlayerState
{
	GENERATED_BODY()
public:
	virtual void Reset() override;
	void ResetLocalStamina();
};

UCLASS()
class CH4_API ANetworkShowcaseGameMode : public ASOGameMode
{
	GENERATED_BODY()
public:
	ANetworkShowcaseGameMode();
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void BeginPlay() override;
	virtual void ResetLevel() override;
	virtual void Logout(AController* Exiting) override;
	static void StopPawnActions(APawn* ControlledPawn);

protected:
	virtual void OnMatchStateSet() override;

private:
	UPROPERTY() TArray<FShowcaseFixture> Fixtures;
	FTimerHandle CinematicTimer;
	UFUNCTION() void GiveStartingItems(APlayerState* MatchPlayer, int32 Count, int32 MatchId);
	UFUNCTION() void HandleClear(APlayerState* MatchPlayer, int32 MatchId);
	UFUNCTION() void HandleDeath(APlayerState* MatchPlayer, int32 MatchId);
};

UCLASS(NotBlueprintable)
class CH4_API ANetworkShowcasePlayerController : public ANetworkGameplayPlayerController
{
	GENERATED_BODY()
public:
	virtual void PlayerTick(float DeltaTime) override;
	UFUNCTION(Exec) void ShowcaseFlare();
	UFUNCTION(Exec) void ShowcaseRetry();
	UFUNCTION(Exec) void ShowcaseSnapshot();
	FString GetShowcaseStatus() const;
	FString GetShowcaseGuide() const;
	int32 GuideIndex = 0;
	bool bGuideVisible = true;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void ClientReset_Implementation() override;

private:
	UPROPERTY() TObjectPtr<class UNetworkShowcaseOverlay> Overlay;
	UFUNCTION(Server, Reliable) void ServerActivateFlare(int32 MatchId);
	UFUNCTION(Server, Reliable) void ServerRetry(int32 MatchId);
	UFUNCTION(Server, Reliable) void ServerStopActions();
	void NextGuide();
	void PreviousGuide();
	void ToggleGuide();
	void RunFlowSmoke();
	float RefreshElapsed = 0.f;
	bool bActionsBlocked = false;
	bool bResultVisible = false;
	FString LastPhase;
	int32 SmokeStage = 0;
	int32 ObservedMatchId = INDEX_NONE;
	double SmokeResultObservedAt = -1.0;
};

UCLASS()
class CH4_API UNetworkShowcaseOverlay : public UUserWidget
{
	GENERATED_BODY()
public:
	void Refresh();
protected:
	virtual void NativeOnInitialized() override;
private:
	UPROPERTY() TObjectPtr<UTextBlock> Status;
	UPROPERTY() TObjectPtr<UTextBlock> Guide;
	UPROPERTY() TObjectPtr<UTextBlock> Result;
	UPROPERTY() TObjectPtr<UBorder> GuidePanel;
	UPROPERTY() TObjectPtr<UBorder> ResultPanel;
	UPROPERTY() TObjectPtr<UButton> RetryButton;
	UFUNCTION() void Retry();
	UFUNCTION() void Leave();
};
