#include "NetworkShowcase.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameMode/SOGameState.h"
#include "Level/SORooftopFlare.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NetworkTestSessionSubsystem.h"
#include "Player/Component/SOBondGunComponent.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "SOInventory/SOBackpack.h"
#include "SOInventory/SOInventoryComponent.h"
#include "SOItem/SOPickupItem.h"
#include "SOMaterial/SOMaterial.h"
#include "TimerManager.h"

void ANetworkShowcasePlayerState::ResetLocalStamina()
{
	GetWorldTimerManager().ClearAllTimersForObject(this);
	const ANetworkShowcasePlayerState* Defaults = GetDefault<ANetworkShowcasePlayerState>();
	// Read the inherited class default rather than introducing a new stamina balance.
	MaxStamina = Defaults->MaxStamina;
	CurrentStamina = MaxStamina;
	MinusStamina = 0.f;
	CurrentDrain = 0.f;
	bCanRun = true;
	bIsClimb = false;
}

void ANetworkShowcasePlayerState::Reset()
{
	Super::Reset();
	ResetLocalStamina();
}

ANetworkShowcaseGameMode::ANetworkShowcaseGameMode()
{
	bRequireClientReadiness = true;
	PlayerControllerClass = ANetworkShowcasePlayerController::StaticClass();
	PlayerStateClass = ANetworkShowcasePlayerState::StaticClass();
	HUDClass = AHUD::StaticClass();
}

void ANetworkShowcaseGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	OnStartingItemsGiven.AddUniqueDynamic(this, &ThisClass::GiveStartingItems);
	OnMatchCleared.AddUniqueDynamic(this, &ThisClass::HandleClear);
	OnPlayerDied.AddUniqueDynamic(this, &ThisClass::HandleDeath);
}

void ANetworkShowcaseGameMode::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("ShowcaseFixture")))
		{
			FShowcaseFixture& Fixture = Fixtures.AddDefaulted_GetRef();
			Fixture.ActorClass = It->GetClass();
			Fixture.Transform = It->GetActorTransform();
			Fixture.Tags = It->Tags;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("SHOWCASE Fixtures=%d"), Fixtures.Num());
}

void ANetworkShowcaseGameMode::GiveStartingItems(APlayerState* MatchPlayer, int32 Count, int32 MatchId)
{
	APawn* ControlledPawn = MatchPlayer ? MatchPlayer->GetPawn() : nullptr;
	USOInventoryComponent* Inventory = ControlledPawn ? ControlledPawn->FindComponentByClass<USOInventoryComponent>() : nullptr;
	int32 Added = 0;
	if (Inventory && MatchId == GetMatchId())
	{
		for (int32 Index = 0; Index < Inventory->GetInventorySlots().Num() && Added < Count; ++Index)
		{
			const int32 Requested = Count - Added;
			Added += Requested - Inventory->AddItemToSlot(Index, TEXT("Bond"), Requested, 0);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("SHOWCASE StartingItems MatchPlayer=%d Requested=%d Added=%d Match=%d"),
		MatchPlayer ? MatchPlayer->GetPlayerId() : -1, Count, Added, MatchId);
	ensureMsgf(Added == Count, TEXT("Showcase starting inventory could not be populated"));
}

void ANetworkShowcaseGameMode::StopPawnActions(APawn* ControlledPawn)
{
	if (!IsValid(ControlledPawn) || !ControlledPawn->HasAuthority())
	{
		return;
	}
	if (USOBondGunComponent* Gun = ControlledPawn->FindComponentByClass<USOBondGunComponent>())
	{
		Gun->ForceUnequip();
	}
	if (USOMaterialInteractionComponent* Interaction = ControlledPawn->FindComponentByClass<USOMaterialInteractionComponent>())
	{
		Interaction->RequestCancelJoin();
		// 지지 중이던 판자에서 손을 뗀다 (함수 이름이 NotifySupportedMaterialJoined → NotifyMaterialJoined로 바뀜)
		Interaction->NotifyMaterialJoined(Interaction->GetSupportedMaterial());
		Interaction->ForceRelease();
	}
	// Release locks owned by the departing/dead player, including backpack inventories.
	for (TActorIterator<AActor> It(ControlledPawn->GetWorld()); It; ++It)
	{
		if (USOInventoryComponent* Inventory = It->FindComponentByClass<USOInventoryComponent>())
		{
			for (int32 Index = 0; Index < Inventory->GetInventorySlots().Num(); ++Index)
			{
				if (const FInventorySlot* Slot = Inventory->GetSlot(Index); Slot && Slot->IsLocked() && Slot->LockOwner == ControlledPawn->GetPlayerState())
				{
					Inventory->UnlockSlot(Index, ControlledPawn->GetPlayerState());
				}
			}
		}
	}
}

void ANetworkShowcaseGameMode::HandleDeath(APlayerState* MatchPlayer, int32 MatchId)
{
	StopPawnActions(MatchPlayer ? MatchPlayer->GetPawn() : nullptr);
	if (ACharacter* Character = Cast<ACharacter>(MatchPlayer ? MatchPlayer->GetPawn() : nullptr))
	{
		Character->GetCharacterMovement()->StopMovementImmediately();
		Character->GetCharacterMovement()->DisableMovement();
	}
	UE_LOG(LogTemp, Display, TEXT("SHOWCASE Death MatchPlayer=%d Match=%d"), MatchPlayer ? MatchPlayer->GetPlayerId() : -1, MatchId);
}

void ANetworkShowcaseGameMode::OnMatchStateSet()
{
	Super::OnMatchStateSet();
	if (GetMatchState() != MatchState::InProgress)
	{
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			StopPawnActions(It->Get() ? It->Get()->GetPawn() : nullptr);
		}
	}
}

void ANetworkShowcaseGameMode::HandleClear(APlayerState* MatchPlayer, int32 MatchId)
{
	// Three-second result transition is a showcase adapter, not a completed cinematic.
	GetWorldTimerManager().SetTimer(CinematicTimer, FTimerDelegate::CreateWeakLambda(this, [this, MatchId]()
	{
		EndCinematic(MatchId);
	}), 3.f, false);
}

void ANetworkShowcaseGameMode::ResetLevel()
{
	GetWorldTimerManager().ClearTimer(CinematicTimer);
	TArray<TWeakObjectPtr<AActor>> ActorsToDestroy;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->IsA<ASOMaterial>() || It->IsA<ASOPickupItem>() || It->IsA<ASOBackpack>())
		{
			ActorsToDestroy.Add(*It);
		}
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APawn* ControlledPawn = It->Get() ? It->Get()->GetPawn() : nullptr)
		{
			StopPawnActions(ControlledPawn);
			ActorsToDestroy.Add(ControlledPawn);
		}
	}
	Super::ResetLevel();
	for (const TWeakObjectPtr<AActor>& Actor : ActorsToDestroy)
	{
		if (Actor.IsValid())
		{
			Actor->Destroy();
		}
	}
	for (const FShowcaseFixture& Fixture : Fixtures)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.TransformScaleMethod = ESpawnActorScaleMethod::OverrideRootScale;
		if (AActor* Actor = GetWorld()->SpawnActor<AActor>(Fixture.ActorClass, Fixture.Transform, Params))
		{
			Actor->Tags = Fixture.Tags;
			ensureMsgf(Actor->GetActorScale3D().Equals(Fixture.Transform.GetScale3D()), TEXT("Showcase fixture scale changed during retry"));
		}
	}
	UE_LOG(LogTemp, Display, TEXT("SHOWCASE Reset Fixtures=%d"), Fixtures.Num());
}

void ANetworkShowcaseGameMode::Logout(AController* Exiting)
{
	StopPawnActions(Exiting ? Exiting->GetPawn() : nullptr);
	Super::Logout(Exiting);
}

void ANetworkShowcasePlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (IsLocalController())
	{
		Overlay = CreateWidget<UNetworkShowcaseOverlay>(this);
		Overlay->AddToViewport(10);
	}
}

void ANetworkShowcasePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Overlay)
	{
		Overlay->RemoveFromParent();
	}
	Super::EndPlay(EndPlayReason);
}

void ANetworkShowcasePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &ThisClass::ToggleGuide);
	InputComponent->BindKey(EKeys::F2, IE_Pressed, this, &ThisClass::NextGuide);
	InputComponent->BindKey(EKeys::F3, IE_Pressed, this, &ThisClass::PreviousGuide);
	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &ThisClass::ShowcaseFlare);
	InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &ThisClass::ShowcaseSnapshot);
}

void ANetworkShowcasePlayerController::ClientReset_Implementation()
{
	Super::ClientReset_Implementation();
	if (ANetworkShowcasePlayerState* State = GetPlayerState<ANetworkShowcasePlayerState>())
	{
		State->ResetLocalStamina();
	}
	GuideIndex = 0;
}

void ANetworkShowcasePlayerController::ToggleGuide()
{
	bGuideVisible = !bGuideVisible;
}

void ANetworkShowcasePlayerController::NextGuide()
{
	GuideIndex = (GuideIndex + 1) % 7;
}

void ANetworkShowcasePlayerController::PreviousGuide()
{
	GuideIndex = (GuideIndex + 6) % 7;
}

void ANetworkShowcasePlayerController::ShowcaseFlare()
{
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	if (State && IsLocalController() && !IsGameMenuOpen())
	{
		ServerActivateFlare(State->GetMatchId());
	}
}

void ANetworkShowcasePlayerController::ServerActivateFlare_Implementation(int32 MatchId)
{
	ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	ASOMatchPlayerState* MatchPlayer = GetPlayerState<ASOMatchPlayerState>();
	if (!State || MatchId != State->GetMatchId() || State->GetMatchPhase() != ESOMatchPhase::InProgress || !MatchPlayer || MatchPlayer->IsDead() || !GetPawn())
	{
		return;
	}
	for (TActorIterator<ASORooftopFlare> It(GetWorld()); It; ++It)
	{
		if (It->IsInRange(GetPawn()))
		{
			const bool bSuccess = It->TryActivate(GetPawn(), MatchId);
			UE_LOG(LogTemp, Display, TEXT("SHOWCASE Flare MatchPlayer=%d Success=%d Match=%d"), MatchPlayer->GetPlayerId(), bSuccess, MatchId);
			return;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("SHOWCASE FlareRejected OutOfRange MatchPlayer=%d"), MatchPlayer->GetPlayerId());
}

void ANetworkShowcasePlayerController::ShowcaseRetry()
{
	if (const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>())
	{
		ServerRetry(State->GetMatchId());
	}
}

void ANetworkShowcasePlayerController::ServerRetry_Implementation(int32 MatchId)
{
	if (ANetworkShowcaseGameMode* Mode = GetWorld()->GetAuthGameMode<ANetworkShowcaseGameMode>())
	{
		Mode->RetryMatch(MatchId);
	}
}

void ANetworkShowcasePlayerController::ServerStopActions_Implementation()
{
	ANetworkShowcaseGameMode::StopPawnActions(GetPawn());
}

void ANetworkShowcasePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	RunFlowSmoke();
	if (!IsLocalController())
	{
		return;
	}
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	const ASOMatchPlayerState* MatchPlayer = GetPlayerState<ASOMatchPlayerState>();
	const bool bBlocked = IsGameMenuOpen() || !State || State->GetMatchPhase() != ESOMatchPhase::InProgress || !MatchPlayer || MatchPlayer->IsDead();
	if (bBlocked && !bActionsBlocked)
	{
		if (ASOPlayerCharacter* LocalCharacter = Cast<ASOPlayerCharacter>(GetPawn()))
		{
			LocalCharacter->CancelHeldInteractionInput();
		}
		ServerStopActions();
	}
	bActionsBlocked = bBlocked;
	const bool bResult = State && (State->GetMatchPhase() == ESOMatchPhase::ClearResult || State->GetMatchPhase() == ESOMatchPhase::FailResult);
	// The base Esc menu restores GameOnly on close. Reapply the result input mode afterward.
	if (IsGameMenuOpen())
	{
		bResultVisible = false;
	}
	if (bResult != bResultVisible && !IsGameMenuOpen())
	{
		bResultVisible = bResult;
		bShowMouseCursor = bResult;
		if (bResult)
		{
			FInputModeGameAndUI Input;
			Input.SetHideCursorDuringCapture(false);
			SetInputMode(Input);
		}
		else
		{
			SetInputMode(FInputModeGameOnly());
		}
	}
	RefreshElapsed += DeltaTime;
	if (RefreshElapsed > 0.2f)
	{
		RefreshElapsed = 0.f;
		if (Overlay)
		{
			Overlay->Refresh();
		}
		const FString Phase = State ? FString::Printf(TEXT("%d:%s"), State->GetMatchId(), *State->GetMatchState().ToString()) : TEXT("None");
		if (Phase != LastPhase)
		{
			LastPhase = Phase;
			ShowcaseSnapshot();
		}
	}
}

FString ANetworkShowcasePlayerController::GetShowcaseStatus() const
{
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	const ASOMatchPlayerState* MatchPlayer = GetPlayerState<ASOMatchPlayerState>();
	return FString::Printf(TEXT("Stick On | %s\n%s\n생존 %d명 | 나: %s | 음성: %s\nV 말하기 · B 음성 감지 · Esc 메뉴 · F1 안내"),
		HasAuthority() ? TEXT("호스트") : TEXT("참가자"), *DescribeReadiness(), State ? State->GetAlivePlayerCount() : 0,
		MatchPlayer && MatchPlayer->IsDead() ? TEXT("사망") : TEXT("생존"), IsVoiceActivationEnabled() ? TEXT("음성 감지") : TEXT("눌러서 말하기"));
}

FString ANetworkShowcasePlayerController::GetShowcaseGuide() const
{
	const TArray<FString> Guides =
	{
		TEXT("01 보급 · 음성\n시작 본드가 각자 1개인지 확인하세요.\nF: 줍기/배낭 착용. 동일 본드 동시 줍기도 시험하세요.\nNumPad 1~6: 진단 슬롯 선택\nM: 출발 선택 → 목적지 선택 → M 이동\nDelete: 선택 아이템 버리기. 다시 주워 수량 확인."),
		TEXT("02 물리 운반 · 지지\n조준한 판자를 E로 잡고 다시 E로 놓습니다.\nAlt+마우스: 기울기, 휠: 거리\nR: 지지/다시 들기\n상대 화면에서도 위치와 상태가 같은지 확인하세요."),
		TEXT("03 접합 · 역할 교체\n한 명이 지지, 다른 한 명이 1/2로 본드건 장착.\n좌클릭으로 판자와 고정면 양쪽 이음새에 분사하세요.\n분사하면 빗나가도 잔량을 소비합니다.\n다른 판자에서는 역할을 바꾸세요.\n못/홀드 접합: J 유지, X 취소. 완료 전 거리 이탈도 시험."),
		TEXT("04 파이프 · 난간 · 스태미나\n본드건을 해제한 뒤 Pipe 표식 기둥에 좌클릭.\nW/S로 이동하고 Space로 이탈합니다.\n낮은 난간을 향해 점프해 매달리기/올라가기를 시험하세요.\n달리기·등반 후 자기 HUD의 스태미나를 확인하세요."),
		TEXT("05 물 · 바람 · 파도\n파도는 90초, 돌풍은 180초 간격입니다.\n낮은 물가와 높은 발판에서 밀림·경고를 비교하세요.\n고정 파이프를 잡은 상태도 비교합니다.\n안내 변경은 성공 판정이 아닙니다. 양쪽 화면을 확인하세요."),
		TEXT("06 옥상 클리어\n건물 옆 등반 구간 또는 표시된 계단을 따라 옥상으로 갑니다.\n옥상 조명탄 가까이에서 T를 누르세요.\n이번에는 참가자가 활성화해 서버 요청을 확인합니다.\n3초 뒤 양쪽 결과와 클리어 시간이 같아야 합니다."),
		TEXT("07 실패 · 재도전 · 종료\n실패 시험은 표시된 붉은 경계 구역으로 두 명 모두 이동.\n전원 사망 후 결과의 재도전 버튼을 누릅니다.\n새 경기에서 보급·판자·잠금·사망 상태가 초기화돼야 합니다.\nEsc 방 나가기 후 새 방 생성·재입장도 시험하세요.\nF8/F9: 상태 로그. 강제 종료 시험은 별도 판에서 진행.")
	};
	return Guides[GuideIndex] + TEXT("\n\nF2 다음 안내 · F3 이전 안내");
}

void ANetworkShowcasePlayerController::ShowcaseSnapshot()
{
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	UE_LOG(LogTemp, Display, TEXT("SHOWCASE Snapshot Role=%s Match=%d Phase=%s Time=%.2f Clear=%.2f Alive=%d"),
		HasAuthority() ? TEXT("Host") : TEXT("Client"), State ? State->GetMatchId() : -1,
		State ? *State->GetMatchState().ToString() : TEXT("None"), State ? State->GetMatchTime() : -1.f,
		State ? State->GetClearTime() : -1.f, State ? State->GetAlivePlayerCount() : -1);
	NetGameplaySnapshot();
}

void ANetworkShowcasePlayerController::RunFlowSmoke()
{
	// Explicit automation only. The test uses the real readiness, death, reset and flare paths.
	if (!FParse::Param(FCommandLine::Get(), TEXT("ShowcaseFlowSmoke")))
	{
		return;
	}
	ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	if (!State)
	{
		return;
	}
	if (ObservedMatchId != State->GetMatchId())
	{
		ObservedMatchId = State->GetMatchId();
		SmokeStage = 0;
		SmokeResultObservedAt = -1.0;
	}
	if (HasAuthority() && IsLocalController() && State->GetMatchId() == 1 && State->GetMatchTime() > 5.f && State->GetMatchPhase() == ESOMatchPhase::InProgress)
	{
		ANetworkShowcaseGameMode* Mode = GetWorld()->GetAuthGameMode<ANetworkShowcaseGameMode>();
		for (APlayerState* MatchPlayer : State->PlayerArray)
		{
			Mode->KillPlayer(MatchPlayer, State->GetMatchId());
		}
	}
	if (IsLocalController() && !HasAuthority() && State->GetMatchPhase() == ESOMatchPhase::FailResult && SmokeStage == 0)
	{
		if (SmokeResultObservedAt < 0.0)
		{
			SmokeResultObservedAt = GetWorld()->GetTimeSeconds();
		}
		if (GetWorld()->GetTimeSeconds() - SmokeResultObservedAt > 1.5)
		{
			++SmokeStage;
			ShowcaseRetry();
		}
	}
	if (State->GetMatchId() == 2 && State->GetMatchPhase() == ESOMatchPhase::InProgress)
	{
		if (HasAuthority() && State->GetMatchTime() > 5.f && SmokeStage == 0)
		{
			for (TActorIterator<ASORooftopFlare> It(GetWorld()); It; ++It)
			{
				for (FConstPlayerControllerIterator Players = GetWorld()->GetPlayerControllerIterator(); Players; ++Players)
				{
					if (APawn* ControlledPawn = Players->Get() ? Players->Get()->GetPawn() : nullptr)
					{
						ControlledPawn->TeleportTo(It->GetActorLocation() + FVector(0, Players->Get()->IsLocalController() ? -150 : 150, 100), FRotator::ZeroRotator);
					}
				}
				break;
			}
			++SmokeStage;
		}
		if (IsLocalController() && !HasAuthority() && State->GetMatchTime() > 7.f && SmokeStage == 0)
		{
			++SmokeStage;
			ShowcaseFlare();
		}
	}
	if (IsLocalController() && !HasAuthority() && State->GetMatchPhase() == ESOMatchPhase::ClearResult)
	{
		if (SmokeResultObservedAt < 0.0)
		{
			SmokeResultObservedAt = GetWorld()->GetTimeSeconds();
		}
		if (SmokeStage == 1 && GetWorld()->GetTimeSeconds() - SmokeResultObservedAt > 0.5)
		{
			ToggleGameMenu();
			SmokeStage = 2;
		}
		else if (SmokeStage == 2)
		{
			ToggleGameMenu();
			SmokeStage = 3;
		}
		else if (SmokeStage == 3)
		{
			if (ensureMsgf(bShowMouseCursor && !IsGameMenuOpen(), TEXT("Showcase result cursor was not restored after closing Esc menu")))
			{
				UE_LOG(LogTemp, Display, TEXT("SHOWCASE ResultMenuRestored"));
			}
			SmokeStage = 4;
		}
	}
}

namespace
{
	UTextBlock* AddShowcaseText(UWidgetTree* Tree, UVerticalBox* Box, int32 Size)
	{
		UTextBlock* Text = Tree->ConstructWidget<UTextBlock>();
		FSlateFontInfo Font = Text->GetFont();
		Font.Size = Size;
		Text->SetFont(Font);
		Text->SetAutoWrapText(true);
		Box->AddChildToVerticalBox(Text)->SetPadding(FMargin(0, 4));
		return Text;
	}
}

void UNetworkShowcaseOverlay::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>();
	WidgetTree->RootWidget = Canvas;
	auto Panel = [&](FVector2D Position, FVector2D Size, FAnchors Anchors, FVector2D Alignment, UBorder*& Border)
	{
		Border = WidgetTree->ConstructWidget<UBorder>();
		Border->SetBrushColor(FLinearColor(0.015f, 0.025f, 0.04f, 0.9f));
		Border->SetPadding(FMargin(16));
		UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Border);
		Slot->SetAnchors(Anchors);
		Slot->SetAlignment(Alignment);
		Slot->SetPosition(Position);
		Slot->SetSize(Size);
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>();
		Border->AddChild(Box);
		return Box;
	};
	UBorder* StatusPanel = nullptr;
	UVerticalBox* StatusBox = Panel(FVector2D(20, 20), FVector2D(550, 135), FAnchors(0, 0), FVector2D::ZeroVector, StatusPanel);
	StatusPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
	Status = AddShowcaseText(WidgetTree, StatusBox, 16);
	UBorder* GuideBorder = nullptr;
	UVerticalBox* GuideBox = Panel(FVector2D(-20, 20), FVector2D(410, 330), FAnchors(1, 0), FVector2D(1, 0), GuideBorder);
	GuidePanel = GuideBorder;
	Guide = AddShowcaseText(WidgetTree, GuideBox, 17);
	UBorder* ResultBorder = nullptr;
	UVerticalBox* ResultBox = Panel(FVector2D::ZeroVector, FVector2D(520, 300), FAnchors(0.5f, 0.5f), FVector2D(0.5f, 0.5f), ResultBorder);
	ResultPanel = ResultBorder;
	Result = AddShowcaseText(WidgetTree, ResultBox, 22);
	RetryButton = WidgetTree->ConstructWidget<UButton>();
	UTextBlock* RetryLabel = WidgetTree->ConstructWidget<UTextBlock>();
	RetryLabel->SetText(FText::FromString(TEXT("실패한 경기 재도전")));
	RetryLabel->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
	RetryButton->AddChild(RetryLabel);
	ResultBox->AddChildToVerticalBox(RetryButton)->SetPadding(FMargin(0, 12));
	RetryButton->OnClicked.AddDynamic(this, &ThisClass::Retry);
	UButton* LeaveButton = WidgetTree->ConstructWidget<UButton>();
	UTextBlock* LeaveLabel = WidgetTree->ConstructWidget<UTextBlock>();
	LeaveLabel->SetText(FText::FromString(TEXT("방 나가기 · 메뉴로")));
	LeaveLabel->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
	LeaveButton->AddChild(LeaveLabel);
	ResultBox->AddChildToVerticalBox(LeaveButton)->SetPadding(FMargin(0, 12));
	LeaveButton->OnClicked.AddDynamic(this, &ThisClass::Leave);
	Refresh();
}

void UNetworkShowcaseOverlay::Refresh()
{
	ANetworkShowcasePlayerController* PC = Cast<ANetworkShowcasePlayerController>(GetOwningPlayer());
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	if (!PC || !Status)
	{
		return;
	}
	Status->SetText(FText::FromString(PC->GetShowcaseStatus()));
	Guide->SetText(FText::FromString(PC->GetShowcaseGuide()));
	GuidePanel->SetVisibility(PC->bGuideVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	const bool bFailed = State && State->GetMatchPhase() == ESOMatchPhase::FailResult;
	const bool bCleared = State && State->GetMatchPhase() == ESOMatchPhase::ClearResult;
	ResultPanel->SetVisibility((bFailed || bCleared) && !PC->IsGameMenuOpen() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	RetryButton->SetVisibility(bFailed ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (State)
	{
		Result->SetText(FText::FromString(FString::Printf(TEXT("%s\n경기 %d · %.1f초\n생존 %d명"),
			bFailed ? TEXT("전원 사망") : TEXT("옥상 도착 · 클리어"), State->GetMatchId(),
			bCleared ? State->GetClearTime() : State->GetMatchTime(), State->GetAlivePlayerCount())));
	}
}

void UNetworkShowcaseOverlay::Retry()
{
	if (ANetworkShowcasePlayerController* PC = Cast<ANetworkShowcasePlayerController>(GetOwningPlayer()))
	{
		PC->ShowcaseRetry();
	}
}

void UNetworkShowcaseOverlay::Leave()
{
	GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->LeaveSession();
}
