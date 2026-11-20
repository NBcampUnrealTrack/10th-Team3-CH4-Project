#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "NetworkTestSessionSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FNetworkTestSessionsChanged);

// Shared by the main menu and network test menus.
UCLASS()
class CH4_API UNetworkTestSessionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category = "Network Test|Sessions")
	void HostSession(bool bGameplayTest = false, bool bShowcase = false);

	// Creates the Steam session first, then opens the requested map as a listen server.
	// bAutoStartMatch lets SOGameMode start once the configured player count has joined.
	UFUNCTION(BlueprintCallable, Category = "Network Test|Sessions")
	void HostSessionOnMap(FName MapName, bool bAutoStartMatch = false);

	UFUNCTION(BlueprintCallable, Category = "Network Test|Sessions")
	void FindSessions();

	UFUNCTION(BlueprintCallable, Category = "Network Test|Sessions")
	void JoinSession(int32 ResultIndex);

	UFUNCTION(BlueprintCallable, Category = "Network Test|Sessions")
	void LeaveSession();
	void QuitGame();
	void BindWindowClose();
	bool IsLeaving() const { return bLeaving; }

	UFUNCTION(BlueprintPure, Category = "Network Test|Sessions")
	FString GetResultLabel(int32 ResultIndex) const;

	UFUNCTION(BlueprintPure, Category = "Network Test|Sessions")
	int32 GetResultCount() const { return Results.Num(); }

	UPROPERTY(BlueprintAssignable, Category = "Network Test|Sessions")
	FNetworkTestSessionsChanged OnChanged;

	UPROPERTY(BlueprintReadOnly, Category = "Network Test|Sessions")
	bool bBusy = false;

	UPROPERTY(BlueprintReadOnly, Category = "Network Test|Sessions")
	FString Status = TEXT("Steam에 로그인한 뒤 방을 만들거나 검색하세요.");

private:
	FName PendingHostMap;
	bool bPendingAutoStartMatch = false;
	void BeginLeave(bool bQuit);
	void FinishLeave();
	bool HandleWindowClose();
	bool CheckLeaveTimeout(float DeltaTime);
	bool bLeaving = false;
	bool bQuitAfterLeave = false;
	double LeaveDeadline = 0;
	FTSTicker::FDelegateHandle LeaveTicker;
	bool PrepareOperation();
	void SetStatus(const FString& Message, bool bInBusy = false);
	void OnCreated(FName SessionName, bool bSuccess);
	void OnStarted(FName SessionName, bool bSuccess);
	void OnFound(bool bSuccess);
	void OnJoined(FName SessionName, EOnJoinSessionCompleteResult::Type Result);
	void OnDestroyed(FName SessionName, bool bSuccess);
	void OnNetworkFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Error);
	void OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error);
	void RecoverFromFailure(const FString& Error);
	void ClearSessionDelegates();

	IOnlineSessionPtr Sessions;
	TSharedPtr<FOnlineSessionSearch> Search;
	TArray<FOnlineSessionSearchResult> Results;
	FDelegateHandle CreateHandle;
	FDelegateHandle StartHandle;
	FDelegateHandle FindHandle;
	FDelegateHandle JoinHandle;
	FDelegateHandle DestroyHandle;
	FDelegateHandle NetworkFailureHandle;
	FDelegateHandle TravelFailureHandle;
	FString RecoveryError;
};
