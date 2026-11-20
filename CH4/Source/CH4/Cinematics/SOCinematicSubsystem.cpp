// SOCinematicSubsystem.cpp

#include "Cinematics/SOCinematicSubsystem.h"

#include "Data/SOLevelBalanceRow.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameMode/SOGameMode.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchState.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "Player/Controller/SOPlayerController.h"
#include "SOLogChannels.h"
#include "UI/SOHUDWidget.h"

namespace
{
	// Scripts/Cinematics/BuildCinematicSequences.py 가 만든다
	const TCHAR* IntroSequencePath = TEXT("/Game/Stick_On/Cinematics/Sequences/LS_Intro.LS_Intro");
	const TCHAR* EscapeSequencePath = TEXT("/Game/Stick_On/Cinematics/Sequences/LS_Escape.LS_Escape");

	// 게임 모드가 쓰는 밸런스 표 (필요 인원). 게임 모드의 값은 밖에서 읽을 수 없어 같은 행을 직접 읽는다
	const TCHAR* BalanceTablePath = TEXT("/Game/Stick_On/Data/DT_LevelBalance.DT_LevelBalance");
	const FName BalanceRowName(TEXT("Default"));

	ULevelSequence* LoadSequence(ESOCinematic Kind)
	{
		return LoadObject<ULevelSequence>(nullptr, Kind == ESOCinematic::Intro ? IntroSequencePath : EscapeSequencePath);
	}

	// 재생 구간 길이 (인트로는 재생 시작이 0이 아니다)
	double GetSequenceSeconds(const ULevelSequence* Sequence, double Fallback)
	{
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return Fallback;
		}
		const TRange<FFrameNumber> Range = MovieScene->GetPlaybackRange();
		const double Frames = static_cast<double>((Range.GetUpperBoundValue() - Range.GetLowerBoundValue()).Value);
		const double Seconds = Frames / MovieScene->GetTickResolution().AsDecimal();
		return Seconds > 0.0 ? Seconds : Fallback;
	}

	int32 GetRequiredPlayers()
	{
		const UDataTable* Table = LoadObject<UDataTable>(nullptr, BalanceTablePath);
		const FSOLevelBalanceRow* Row = Table ? Table->FindRow<FSOLevelBalanceRow>(BalanceRowName, TEXT("SOCinematic")) : nullptr;
		return Row ? FMath::Max(1, Row->RequiredPlayerCount) : 2;
	}
}

bool USOCinematicSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

void USOCinematicSubsystem::Deinitialize()
{
	Stop();
	Super::Deinitialize();
}

TStatId USOCinematicSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USOCinematicSubsystem, STATGROUP_Tickables);
}

void USOCinematicSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	UWorld* World = GetWorld();
	const ASOGameState* GameState = World ? World->GetGameState<ASOGameState>() : nullptr;
	if (!GameState)
	{
		return;
	}

	TickServerIntro();

	// 단계는 GameState 복제로 오므로 서버·클라이언트가 같은 판단을 한다
	const ESOMatchPhase Phase = GameState->GetMatchPhase();
	const int32 MatchId = GameState->GetMatchId();

	if (Phase == ESOMatchPhase::ClearCinematic && (Playing != ESOCinematic::Escape || EscapeMatchId != MatchId))
	{
		Stop();
		EscapeMatchId = MatchId;
		Play(ESOCinematic::Escape);
	}
	// 인트로는 경기가 시작되면(캐릭터 스폰) 정리
	else if (Playing == ESOCinematic::Intro && Phase != ESOMatchPhase::WaitingToStart && Phase != ESOMatchPhase::None)
	{
		Stop();
	}
	// 탈출은 결과 단계까지 마지막 프레임(암전)을 유지하고, 다음 판이 되면 정리
	else if (Playing == ESOCinematic::Escape && Phase != ESOMatchPhase::ClearCinematic && Phase != ESOMatchPhase::ClearResult)
	{
		Stop();
	}

	if (EndCinematicTime >= 0.0 && World->GetTimeSeconds() >= EndCinematicTime)
	{
		EndCinematicTime = -1.0;
		if (ASOGameMode* GameMode = World->GetAuthGameMode<ASOGameMode>())
		{
			GameMode->EndCinematic(EscapeMatchId);
		}
	}
}

void USOCinematicSubsystem::TickServerIntro()
{
	UWorld* World = GetWorld();
	ASOGameMode* GameMode = World->GetAuthGameMode<ASOGameMode>();
	const ASOGameState* GameState = World->GetGameState<ASOGameState>();
	if (!GameMode || GameState->GetMatchPhase() != ESOMatchPhase::WaitingToStart)
	{
		IntroEndTime = -1.0;
		return;
	}

	// 인트로가 끝났다: 경기 시작 (인원이 빠졌으면 게임 모드가 거절하고, 다시 모이면 다음 Tick 에 재시도)
	if (IntroEndTime >= 0.0)
	{
		if (World->GetTimeSeconds() >= IntroEndTime)
		{
			IntroEndTime = -1.0;
			bIntroDone = true;
			GameMode->StartMatch();
		}
		return;
	}

	if (GameMode->GetNumPlayers() < GetRequiredPlayers())
	{
		return;
	}

	// 재도전 판은 인트로 없이 바로
	ULevelSequence* Intro = bIntroDone ? nullptr : LoadSequence(ESOCinematic::Intro);
	if (!Intro)
	{
		bIntroDone = true;
		GameMode->StartMatch();
		return;
	}

	const double Seconds = GetSequenceSeconds(Intro, 0.0);
	IntroEndTime = World->GetTimeSeconds() + Seconds;
	UE_LOG(LogSOMatch, Log, TEXT("Intro cinematic for %d players (%.1fs), then StartMatch"), GameMode->GetNumPlayers(), Seconds);
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (ASOPlayerController* PC = Cast<ASOPlayerController>(It->Get()))
		{
			PC->ClientPlayIntro();
		}
	}
}

void USOCinematicSubsystem::PlayIntroLocal()
{
	const ASOGameState* GameState = GetWorld() ? GetWorld()->GetGameState<ASOGameState>() : nullptr;
	if (Playing == ESOCinematic::None && (!GameState || GameState->GetMatchPhase() == ESOMatchPhase::WaitingToStart))
	{
		Play(ESOCinematic::Intro);
	}
}

void USOCinematicSubsystem::Play(ESOCinematic Kind)
{
	UWorld* World = GetWorld();
	ULevelSequence* Sequence = LoadSequence(Kind);
	const bool bEscape = Kind == ESOCinematic::Escape;
	const double Seconds = GetSequenceSeconds(Sequence, bEscape ? 15.0 : 0.0);

	Playing = Kind;
	if (bEscape)
	{
		EndCinematicTime = World->GetAuthGameMode() ? World->GetTimeSeconds() + Seconds : -1.0;
	}
	UE_LOG(LogSOMatch, Log, TEXT("%s cinematic (%.1fs)%s"), bEscape ? TEXT("Escape") : TEXT("Intro"), Seconds,
		Sequence ? TEXT("") : TEXT(" - sequence missing"));

	// 화면이 없는 데디케이티드 서버는 시간만 잰다
	if (!Sequence || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	FMovieSceneSequencePlaybackSettings Settings;
	Settings.bPauseAtEnd = true; // 마지막 암전 프레임에서 멈춤
	Settings.bDisableMovementInput = true;
	Settings.bDisableLookAtInput = true;
	Settings.bHidePlayer = true;
	Settings.bHideHud = true;

	ALevelSequenceActor* Actor = nullptr;
	SequencePlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(World, Sequence, Settings, Actor);
	SequenceActor = Actor;
	SetLocalPresentationHidden(true, bEscape);
	if (SequencePlayer)
	{
		SequencePlayer->Play();
	}
}

void USOCinematicSubsystem::Stop()
{
	if (Playing == ESOCinematic::None)
	{
		return;
	}
	Playing = ESOCinematic::None;
	EndCinematicTime = -1.0;

	if (SequencePlayer)
	{
		SequencePlayer->Stop();
	}
	if (SequenceActor)
	{
		SequenceActor->Destroy();
	}
	SequencePlayer = nullptr;
	SequenceActor = nullptr;
	SetLocalPresentationHidden(false, false);

	// 시퀀스는 끝날 때 재생 전 시점으로 되돌리는데, 인트로는 캐릭터가 생기기 전에 시작해서
	// 컨트롤러 자신(캡슐 가운데, 가슴 높이)으로 돌아간다. 그 경우만 캐릭터 카메라로 되돌린다
	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PC = It->Get();
			if (PC && PC->IsLocalController() && PC->GetPawn() && PC->GetViewTarget() == PC)
			{
				PC->SetViewTarget(PC->GetPawn());
			}
		}
	}
}

void USOCinematicSubsystem::SetLocalPresentationHidden(bool bHidden, bool bHidePawns)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (bHidden && bHidePawns)
	{
		// 시퀀스의 인부 둘이 플레이어 역할이라 실제 캐릭터(와 든 물건)는 화면에서 뺀다
		HiddenPawns.Reset();
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			APawn* Pawn = *It;
			if (!Pawn->GetPlayerState() || Pawn->IsHidden())
			{
				continue;
			}
			TArray<AActor*> Attached;
			Pawn->GetAttachedActors(Attached, true, true);
			Attached.Add(Pawn);
			for (AActor* Actor : Attached)
			{
				if (Actor && !Actor->IsHidden())
				{
					Actor->SetActorHiddenInGame(true);
					HiddenPawns.Add(Actor);
				}
			}
		}
	}
	else if (!bHidden)
	{
		for (const TWeakObjectPtr<AActor>& Actor : HiddenPawns)
		{
			if (Actor.IsValid())
			{
				Actor->SetActorHiddenInGame(false);
			}
		}
		HiddenPawns.Reset();
	}

	// HUD 는 UMG 라 bHideHud 로 안 숨는다
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC || !PC->IsLocalController())
		{
			continue;
		}
		if (const ASOPlayerController* SOPC = Cast<ASOPlayerController>(PC))
		{
			if (USOHUDWidget* HUD = SOPC->GetHUDWidget())
			{
				if (bHidden && !bHUDHidden)
				{
					SavedHUDVisibility = HUD->GetVisibility();
					HUD->SetVisibility(ESlateVisibility::Collapsed);
					bHUDHidden = true;
				}
				else if (!bHidden && bHUDHidden)
				{
					HUD->SetVisibility(SavedHUDVisibility);
					bHUDHidden = false;
				}
			}
		}
		if (APawn* Pawn = PC->GetPawn())
		{
			bHidden ? Pawn->DisableInput(PC) : Pawn->EnableInput(PC);
		}
	}
}
