#include "NetworkTestSessionSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Interfaces/VoiceInterface.h"
#include "NetworkTestPlayerController.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Kismet/GameplayStatics.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"

// 테스트 코드 작성 필요: 두 Steam 계정에서 생성/검색/참가, 오래된 결과, 연결 실패 후 재시도를 검증한다.

namespace
{
	const FName ProjectKey(TEXT("STICK_ON_TEST"));
	const FString ProjectValue(TEXT("StickOn_NetworkTest_v1"));
	const FName TestMap(TEXT("/Game/Stick_On/TestMaps/Player_Test/L_TestPlayer"));
	const FName MenuMap(TEXT("/Game/Stick_On/Maps/L_MainMenu"));
}

void UNetworkTestSessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	NetworkFailureHandle = GEngine->OnNetworkFailure().AddUObject(this, &ThisClass::OnNetworkFailure);
	TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &ThisClass::OnTravelFailure);
}

void UNetworkTestSessionSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(LeaveTicker);
	if (UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient())
	{
		if (Viewport->OnWindowCloseRequested().IsBoundToObject(this))
		{
			Viewport->OnWindowCloseRequested().Unbind();
		}
	}
	ClearSessionDelegates();
	if (GEngine)
	{
		GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	}
	Search.Reset();
	Sessions.Reset();
	Super::Deinitialize();
}

void UNetworkTestSessionSubsystem::ClearSessionDelegates()
{
	if (Sessions.IsValid())
	{
		Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
		Sessions->ClearOnStartSessionCompleteDelegate_Handle(StartHandle);
		Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
		Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
		Sessions->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
	}
}

void UNetworkTestSessionSubsystem::SetStatus(const FString& Message, bool bInBusy)
{
	Status = Message;
	bBusy = bInBusy;
	UE_LOG(LogTemp, Display, TEXT("NET_TEST_SESSION Busy=%d Status=%s"), bBusy, *Status);
	OnChanged.Broadcast();
}

bool UNetworkTestSessionSubsystem::PrepareOperation()
{
	if (bBusy)
	{
		return false;
	}
	IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld());
	if (!Online || Online->GetSubsystemName() != FName(TEXT("STEAM")))
	{
		SetStatus(TEXT("Steam 초기화 실패: Steam 로그인 후 별도 게임 프로세스로 실행하세요."));
		return false;
	}
	const IOnlineIdentityPtr Identity = Online->GetIdentityInterface();
	if (!Identity.IsValid() || Identity->GetLoginStatus(0) != ELoginStatus::LoggedIn)
	{
		SetStatus(TEXT("Steam 로그인이 필요합니다."));
		return false;
	}
	Sessions = Online->GetSessionInterface();
	if (!Sessions.IsValid() || !GetGameInstance()->GetFirstLocalPlayerController())
	{
		SetStatus(TEXT("로컬 플레이어 또는 세션 인터페이스를 찾을 수 없습니다."));
		return false;
	}
	if (Sessions->GetNamedSession(NAME_GameSession))
	{
		SetStatus(TEXT("기존 세션이 있습니다. '세션 정리' 후 다시 시도하세요."));
		return false;
	}
	RecoveryError.Reset();
	return true;
}

void UNetworkTestSessionSubsystem::HostSession(bool bGameplayTest, bool bShowcase)
{
	const FName Destination = bShowcase ? FName(TEXT("/Game/Stick_On/TestMaps/Network/L_CoopShowcase"))
		: bGameplayTest ? FName(TEXT("/Game/Project/Tests/Network/L_NetworkGameplay")) : TestMap;
	HostSessionOnMap(Destination);
}

void UNetworkTestSessionSubsystem::HostSessionOnMap(FName MapName, bool bAutoStartMatch)
{
	if (!PrepareOperation())
	{
		return;
	}
	if (MapName.IsNone())
	{
		SetStatus(TEXT("게임 맵이 지정되지 않았습니다."));
		return;
	}
	Results.Reset();
	PendingHostMap = MapName;
	bPendingAutoStartMatch = bAutoStartMatch;
	FOnlineSessionSettings Settings;
	Settings.NumPublicConnections = 2;
	Settings.bIsLANMatch = false;
	Settings.bIsDedicated = false;
	Settings.bShouldAdvertise = true;
	Settings.bUsesPresence = true;
	Settings.bUseLobbiesIfAvailable = true;
	Settings.bAllowJoinInProgress = true;
	Settings.bAllowInvites = true;
	Settings.bAllowJoinViaPresence = true;
	Settings.Set(ProjectKey, ProjectValue, EOnlineDataAdvertisementType::ViaOnlineService);
	SetStatus(TEXT("Steam 방 생성 중..."), true);
	CreateHandle = Sessions->AddOnCreateSessionCompleteDelegate_Handle(
		FOnCreateSessionCompleteDelegate::CreateUObject(this, &ThisClass::OnCreated));
	if (!Sessions->CreateSession(0, NAME_GameSession, Settings) && CreateHandle.IsValid())
	{
		OnCreated(NAME_GameSession, false);
	}
}

void UNetworkTestSessionSubsystem::OnCreated(FName SessionName, bool bSuccess)
{
	Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
	if (!bSuccess)
	{
		SetStatus(TEXT("방 생성 실패. 기존 세션이 남았다면 세션 정리 후 재시도하세요."));
		return;
	}
	StartHandle = Sessions->AddOnStartSessionCompleteDelegate_Handle(
		FOnStartSessionCompleteDelegate::CreateUObject(this, &ThisClass::OnStarted));
	if (!Sessions->StartSession(NAME_GameSession) && StartHandle.IsValid())
	{
		OnStarted(NAME_GameSession, false);
	}
}

void UNetworkTestSessionSubsystem::OnStarted(FName SessionName, bool bSuccess)
{
	Sessions->ClearOnStartSessionCompleteDelegate_Handle(StartHandle);
	if (!bSuccess)
	{
		RecoverFromFailure(TEXT("온라인 세션 시작 실패"));
		return;
	}
	SetStatus(TEXT("방 생성 완료. 게임 맵으로 이동 중..."), true);
	const FString Options = bPendingAutoStartMatch ? TEXT("listen?AutoStartMatch") : TEXT("listen");
	UGameplayStatics::OpenLevel(this, PendingHostMap, true, Options);
}

void UNetworkTestSessionSubsystem::FindSessions()
{
	if (!PrepareOperation())
	{
		return;
	}
	Results.Reset();
	Search = MakeShared<FOnlineSessionSearch>();
	Search->MaxSearchResults = 100;
	Search->bIsLanQuery = false;
	Search->QuerySettings.Set(SEARCH_LOBBIES, true, EOnlineComparisonOp::Equals);
	Search->QuerySettings.Set(ProjectKey, ProjectValue, EOnlineComparisonOp::Equals);
	SetStatus(TEXT("Steam 방 검색 중..."), true);
	FindHandle = Sessions->AddOnFindSessionsCompleteDelegate_Handle(
		FOnFindSessionsCompleteDelegate::CreateUObject(this, &ThisClass::OnFound));
	if (!Sessions->FindSessions(0, Search.ToSharedRef()) && FindHandle.IsValid())
	{
		OnFound(false);
	}
}

void UNetworkTestSessionSubsystem::OnFound(bool bSuccess)
{
	Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
	Results.Reset();
	if (bSuccess && Search.IsValid())
	{
		for (const FOnlineSessionSearchResult& Result : Search->SearchResults)
		{
			FString Value;
			if (Result.IsValid() && Result.Session.SessionSettings.Get(ProjectKey, Value)
				&& Value == ProjectValue && Result.Session.NumOpenPublicConnections > 0)
			{
				Results.Add(Result);
			}
		}
	}
	SetStatus(bSuccess ? FString::Printf(TEXT("참가 가능한 방 %d개. 참가할 방을 선택하세요."), Results.Num())
		: TEXT("방 검색 실패. Steam 연결을 확인하고 다시 검색하세요."));
}

FString UNetworkTestSessionSubsystem::GetResultLabel(int32 ResultIndex) const
{
	if (!Results.IsValidIndex(ResultIndex))
	{
		return FString();
	}
	const FOnlineSession& Session = Results[ResultIndex].Session;
	const int32 Capacity = Session.SessionSettings.NumPublicConnections;
	return FString::Printf(TEXT("%s — %d/%d — 참가"), *Session.OwningUserName,
		Capacity - Session.NumOpenPublicConnections, Capacity);
}

void UNetworkTestSessionSubsystem::JoinSession(int32 ResultIndex)
{
	if (!PrepareOperation())
	{
		return;
	}
	if (!Results.IsValidIndex(ResultIndex))
	{
		SetStatus(TEXT("유효하지 않은 검색 결과입니다. 다시 검색하세요."));
		return;
	}
	FOnlineSessionSearchResult Selected = Results[ResultIndex];
	// Steam treats these flags as equivalent. These results came from lobby search only.
	Selected.Session.SessionSettings.bUsesPresence = true;
	Selected.Session.SessionSettings.bUseLobbiesIfAvailable = true;
	SetStatus(TEXT("선택한 방에 참가 중..."), true);
	JoinHandle = Sessions->AddOnJoinSessionCompleteDelegate_Handle(
		FOnJoinSessionCompleteDelegate::CreateUObject(this, &ThisClass::OnJoined));
	if (!Sessions->JoinSession(0, NAME_GameSession, Selected) && JoinHandle.IsValid())
	{
		OnJoined(NAME_GameSession, EOnJoinSessionCompleteResult::UnknownError);
	}
}

void UNetworkTestSessionSubsystem::OnJoined(FName SessionName, EOnJoinSessionCompleteResult::Type Result)
{
	Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
	if (Result != EOnJoinSessionCompleteResult::Success)
	{
		RecoverFromFailure(FString::Printf(TEXT("방 참가 실패 (코드 %d). 방이 닫혔거나 가득 찼을 수 있습니다."), int32(Result)));
		return;
	}
	FString Address;
	APlayerController* Controller = GetGameInstance()->GetFirstLocalPlayerController();
	if (!Controller || !Sessions->GetResolvedConnectString(NAME_GameSession, Address) || Address.IsEmpty())
	{
		RecoverFromFailure(TEXT("호스트 접속 주소를 확인할 수 없습니다."));
		return;
	}
	SetStatus(TEXT("호스트에 연결 중..."), true);
	Controller->ClientTravel(Address, TRAVEL_Absolute);
}

void UNetworkTestSessionSubsystem::LeaveSession()
{
	BeginLeave(false);
}

void UNetworkTestSessionSubsystem::QuitGame()
{
	BeginLeave(true);
}

void UNetworkTestSessionSubsystem::BindWindowClose()
{
	if (UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient())
	{
		Viewport->OnWindowCloseRequested().BindUObject(this, &ThisClass::HandleWindowClose);
	}
}

bool UNetworkTestSessionSubsystem::HandleWindowClose()
{
	if (ANetworkTestPlayerController* PC = Cast<ANetworkTestPlayerController>(GetGameInstance()->GetFirstLocalPlayerController()))
	{
		if (!PC->IsGameMenuOpen())
		{
			PC->ToggleGameMenu();
		}
	}
	QuitGame();
	return false;
}

bool UNetworkTestSessionSubsystem::CheckLeaveTimeout(float DeltaTime)
{
	if (FPlatformTime::Seconds() >= LeaveDeadline)
	{
		if (Sessions.IsValid())
		{
			Sessions->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
		}
		bLeaving = false;
		SetStatus(TEXT("세션 정리 시간 초과. 방 나가기 또는 종료를 다시 시도하세요."));
		return false;
	}
	return bLeaving;
}

void UNetworkTestSessionSubsystem::BeginLeave(bool bQuit)
{
	if (bLeaving)
	{
		return;
	}
	// Permit leaving after travel, but never interrupt an in-flight create/search/join callback.
	if (CreateHandle.IsValid() || StartHandle.IsValid() || FindHandle.IsValid() || JoinHandle.IsValid())
	{
		SetStatus(TEXT("온라인 요청 처리 중입니다. 완료 후 다시 종료하세요."), true);
		return;
	}
	bLeaving = true;
	bQuitAfterLeave = bQuit;
	if (ANetworkTestPlayerController* PC = Cast<ANetworkTestPlayerController>(GetGameInstance()->GetFirstLocalPlayerController()))
	{
		PC->NetworkTestStopVoice();
	}
	if (IOnlineSubsystem* Online = Online::GetSubsystem(GetWorld()))
	{
		Sessions = Online->GetSessionInterface();
		if (IOnlineVoicePtr Voice = Online->GetVoiceInterface())
		{
			Voice->StopNetworkedVoice(0);
			Voice->UnregisterLocalTalker(0);
			Voice->RemoveAllRemoteTalkers();
			Voice->ClearVoicePackets();
		}
	}
	if (!Sessions.IsValid() || !Sessions->GetNamedSession(NAME_GameSession))
	{
		FinishLeave();
		return;
	}
	SetStatus(TEXT("세션 정리 중..."), true);
	LeaveDeadline = FPlatformTime::Seconds() + 15.0;
	FTSTicker::GetCoreTicker().RemoveTicker(LeaveTicker);
	LeaveTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::CheckLeaveTimeout));
	DestroyHandle = Sessions->AddOnDestroySessionCompleteDelegate_Handle(
		FOnDestroySessionCompleteDelegate::CreateUObject(this, &ThisClass::OnDestroyed));
	if (!Sessions->DestroySession(NAME_GameSession) && DestroyHandle.IsValid())
	{
		OnDestroyed(NAME_GameSession, false);
	}
}

void UNetworkTestSessionSubsystem::OnDestroyed(FName SessionName, bool bSuccess)
{
	FTSTicker::GetCoreTicker().RemoveTicker(LeaveTicker);
	Sessions->ClearOnDestroySessionCompleteDelegate_Handle(DestroyHandle);
	if (!bSuccess)
	{
		bLeaving = false;
		SetStatus(TEXT("세션 정리 실패. 다시 시도하거나 게임을 재실행하세요."));
		return;
	}
	FinishLeave();
}

void UNetworkTestSessionSubsystem::FinishLeave()
{
	bLeaving = false;
	Results.Reset();
	SetStatus(RecoveryError.IsEmpty() ? TEXT("세션 정리 완료.") : RecoveryError);
	RecoveryError.Reset();
	if (bQuitAfterLeave)
	{
		UKismetSystemLibrary::QuitGame(this, GetGameInstance()->GetFirstLocalPlayerController(), EQuitPreference::Quit, false);
	}
	else
	{
		UGameplayStatics::OpenLevel(this, MenuMap);
	}
}

void UNetworkTestSessionSubsystem::RecoverFromFailure(const FString& Error)
{
	if (bLeaving || IsEngineExitRequested())
	{
		return;
	}
	ClearSessionDelegates();
	RecoveryError = Error;
	if (Sessions.IsValid() && Sessions->GetNamedSession(NAME_GameSession))
	{
		LeaveSession();
	}
	else
	{
		SetStatus(Error);
		UGameplayStatics::OpenLevel(this, MenuMap);
	}
}

void UNetworkTestSessionSubsystem::OnNetworkFailure(UWorld* World, UNetDriver* Driver,
	ENetworkFailure::Type Type, const FString& Error)
{
	if (World == GetWorld() && Sessions.IsValid())
	{
		// 호스트가 나가거나 응답이 끊기면 엔진 오류 문구 대신 알아듣기 쉬운 말로 메뉴에 띄운다
		const bool bLostHost = Type == ENetworkFailure::ConnectionLost || Type == ENetworkFailure::ConnectionTimeout
			|| Type == ENetworkFailure::FailureReceived;
		RecoverFromFailure(bLostHost ? FString(TEXT("방장과 연결이 끊겼어요. 방이 닫혔을 수 있어요."))
			: TEXT("연결 실패: ") + Error);
	}
}

void UNetworkTestSessionSubsystem::OnTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error)
{
	if (World == GetWorld() && Sessions.IsValid())
	{
		RecoverFromFailure(TEXT("맵 이동 실패: ") + Error);
	}
}
