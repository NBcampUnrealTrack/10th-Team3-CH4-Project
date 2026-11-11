#include "NetworkGameplayPlayerController.h"

#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SOInventory/SOBackpack.h"
#include "SOInventory/SOInventoryComponent.h"
#include "SOItem/SOPickupItem.h"
#include "SOMaterial/SOMaterial.h"
#include "UI/SOHUDWidget.h"
#include "UObject/ConstructorHelpers.h"
#include "TimerManager.h"

ANetworkGameplayPlayerController::ANetworkGameplayPlayerController()
{
	static ConstructorHelpers::FClassFinder<USOHUDWidget> WidgetClass(TEXT("/Game/UI/WBP_SOHUD"));
	GameplayHUDClass = WidgetClass.Class;
}

void ANetworkGameplayPlayerController::BeginPlay()
{
	Super::BeginPlay();
	// Timers also observe server-side remote controllers, which do not run PlayerTick.
	GetWorldTimerManager().SetTimer(GameplayTimer, this, &ThisClass::PollGameplay, 0.5f, true);
}

bool ANetworkGameplayPlayerController::CanRequestGameplay() const
{
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	const ASOMatchPlayerState* PS = GetPlayerState<ASOMatchPlayerState>();
	return IsLocalController() && GetPawn() && State && State->GetMatchPhase() == ESOMatchPhase::InProgress
		&& PS && !PS->IsDead() && !IsGameMenuOpen();
}

USOInventoryComponent* ANetworkGameplayPlayerController::GetInventory() const
{
	return GetPawn() ? GetPawn()->FindComponentByClass<USOInventoryComponent>() : nullptr;
}

USOInventoryComponent* ANetworkGameplayPlayerController::ResolveSlot(int32 FlatIndex, int32& OutIndex) const
{
	USOInventoryComponent* Inventory = GetInventory();
	OutIndex = FlatIndex;
	if (!Inventory || FlatIndex < 0)
	{
		return nullptr;
	}
	const int32 BaseCount = Inventory->GetInventorySlots().Num();
	if (FlatIndex >= BaseCount)
	{
		OutIndex -= BaseCount;
		ASOBackpack* Backpack = Inventory->GetEquippedBackpack();
		Inventory = IsValid(Backpack) ? Backpack->GetInventoryComponent() : nullptr;
	}
	return Inventory && Inventory->GetSlot(OutIndex) ? Inventory : nullptr;
}

void ANetworkGameplayPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	InputComponent->BindKey(EKeys::P, IE_Pressed, this, &ThisClass::Pickup);
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &ThisClass::Equip);
	InputComponent->BindKey(EKeys::G, IE_Pressed, this, &ThisClass::GrabRelease);
	InputComponent->BindKey(EKeys::H, IE_Pressed, this, &ThisClass::Support);
	InputComponent->BindKey(EKeys::J, IE_Pressed, this, &ThisClass::BeginJoinHold);
	InputComponent->BindKey(EKeys::J, IE_Released, this, &ThisClass::CancelJoinHold);
	InputComponent->BindKey(EKeys::X, IE_Pressed, this, &ThisClass::CancelJoinHold);
	InputComponent->BindKey(EKeys::M, IE_Pressed, this, &ThisClass::MoveSelected);
	InputComponent->BindKey(EKeys::Delete, IE_Pressed, this, &ThisClass::DropSelected);
	InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &ThisClass::NetGameplaySnapshot);
	const TArray<FKey> Keys = { EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix };
	for (int32 Index = 0; Index < Keys.Num(); ++Index)
	{
		FInputKeyBinding Binding(FInputChord(Keys[Index]), IE_Pressed);
		Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Index]()
		{
			SelectSlot(Index);
		});
		InputComponent->KeyBindings.Add(Binding);
	}
}

void ANetworkGameplayPlayerController::Pickup()
{
	NetGameplayAction(TEXT("Pickup"));
}

void ANetworkGameplayPlayerController::Equip()
{
	NetGameplayAction(TEXT("Equip"));
}

void ANetworkGameplayPlayerController::GrabRelease()
{
	NetGameplayAction(TEXT("GrabRelease"));
}

void ANetworkGameplayPlayerController::Support()
{
	NetGameplayAction(TEXT("Support"));
}

void ANetworkGameplayPlayerController::NetGameplayAction(FName Action)
{
	const bool bCleanup = Action == TEXT("Cancel");
	if ((!CanRequestGameplay() && !bCleanup) || !IsLocalController())
	{
		return;
	}
	USOInventoryComponent* Inventory = GetInventory();
	USOMaterialInteractionComponent* Material = GetPawn() ? GetPawn()->FindComponentByClass<USOMaterialInteractionComponent>() : nullptr;
	LastGameplayAction = FString::Printf(TEXT("Requested %s (check replicated state)"), *Action.ToString());
	UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Request Player=%d Action=%s"), PlayerState ? PlayerState->GetPlayerId() : -1, *Action.ToString());
	if (Action == TEXT("Pickup") && Inventory)
	{
		Inventory->RequestPickup();
	}
	else if (Action == TEXT("Equip") && Inventory)
	{
		Inventory->RequestEquipBackpack();
	}
	else if (Material)
	{
		if (Action == TEXT("GrabRelease"))
		{
			if (Material->GetCarriedMaterial())
			{
				Material->RequestRelease();
			}
			else
			{
				Material->RequestGrab();
			}
		}
		else if (Action == TEXT("Support"))
		{
			Material->RequestToggleSupport();
		}
		else if (Action == TEXT("Begin"))
		{
			Material->RequestBeginJoinAuto();
		}
		else if (Action == TEXT("Complete"))
		{
			Material->RequestCompleteJoin();
		}
		else if (bCleanup)
		{
			Material->RequestCancelJoin();
		}
	}
}

void ANetworkGameplayPlayerController::BeginJoinHold()
{
	if (CanRequestGameplay() && !bJoinHeld)
	{
		bJoinHeld = true;
		bCompleteSent = false;
		NetGameplayAction(TEXT("Begin"));
	}
}

void ANetworkGameplayPlayerController::CancelJoinHold()
{
	bJoinHeld = false;
	NetGameplayAction(TEXT("Cancel"));
	MoveSource = INDEX_NONE;
}

void ANetworkGameplayPlayerController::SelectSlot(int32 Index)
{
	SelectedSlot = Index;
}

void ANetworkGameplayPlayerController::MoveSelected()
{
	if (!CanRequestGameplay())
	{
		return;
	}
	if (MoveSource == INDEX_NONE)
	{
		MoveSource = SelectedSlot;
		LastGameplayAction = TEXT("Select destination NumPad 1-6, then M. X cancels selection.");
	}
	else
	{
		NetInventoryMove(MoveSource, SelectedSlot);
		MoveSource = INDEX_NONE;
	}
}

void ANetworkGameplayPlayerController::NetInventoryMove(int32 Source, int32 Target)
{
	int32 SourceIndex = 0;
	int32 TargetIndex = 0;
	USOInventoryComponent* SourceInventory = ResolveSlot(Source, SourceIndex);
	USOInventoryComponent* TargetInventory = ResolveSlot(Target, TargetIndex);
	USOInventoryComponent* Inventory = GetInventory();
	if (CanRequestGameplay() && Inventory && SourceInventory && TargetInventory)
	{
		// Both reliable RPCs use the owned Pawn component, including backpack access.
		Inventory->Server_BeginDrag(SourceInventory, SourceIndex);
		Inventory->Server_EndDrag(SourceInventory, SourceIndex, TargetInventory, TargetIndex);
		LastGameplayAction = FString::Printf(TEXT("Requested move %d -> %d"), Source + 1, Target + 1);
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Move Source=%d Target=%d"), Source, Target);
	}
}

void ANetworkGameplayPlayerController::DropSelected()
{
	NetInventoryDrop(SelectedSlot);
}

void ANetworkGameplayPlayerController::NetInventoryDrop(int32 Source)
{
	int32 SourceIndex = 0;
	USOInventoryComponent* SourceInventory = ResolveSlot(Source, SourceIndex);
	USOInventoryComponent* Inventory = GetInventory();
	if (CanRequestGameplay() && Inventory && SourceInventory)
	{
		Inventory->Server_BeginDrag(SourceInventory, SourceIndex);
		Inventory->Server_DropSlot(SourceInventory, SourceIndex);
		LastGameplayAction = FString::Printf(TEXT("Requested drop slot %d"), Source + 1);
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Drop Source=%d"), Source);
	}
}

void ANetworkGameplayPlayerController::RefreshBindings()
{
	if (!IsLocalController() || !GetPawn() || BoundPawn.Get() == GetPawn())
	{
		return;
	}
	if (Interaction.IsValid())
	{
		Interaction->RequestCancelJoin();
		Interaction->OnJoinRejected.RemoveDynamic(this, &ThisClass::OnJoinRejected);
	}
	BoundPawn = GetPawn();
	Interaction = GetPawn()->FindComponentByClass<USOMaterialInteractionComponent>();
	bJoinHeld = false;
	MoveSource = INDEX_NONE;
	if (Interaction.IsValid())
	{
		Interaction->OnJoinRejected.AddUniqueDynamic(this, &ThisClass::OnJoinRejected);
	}
	if (!GameplayHUD && GameplayHUDClass)
	{
		GameplayHUD = CreateWidget<USOHUDWidget>(this, GameplayHUDClass);
		if (GameplayHUD)
		{
			GameplayHUD->AddToViewport(-1);
			GameplayHUD->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
	}
	if (GameplayHUD)
	{
		GameplayHUD->BindPawn(GetPawn());
	}
	UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Bound Pawn=%s Inventory=%d Interaction=%d GrabPoint=%d HUD=%d"),
		*GetNameSafe(GetPawn()), GetInventory() != nullptr, Interaction.IsValid(),
		GetPawn()->FindComponentByTag<USceneComponent>(TEXT("GrabPoint")) != nullptr, GameplayHUD != nullptr);
}

void ANetworkGameplayPlayerController::OnJoinRejected(EJoinRejectReason Reason)
{
	bJoinHeld = false;
	LastGameplayAction = TEXT("Join rejected: ") + StaticEnum<EJoinRejectReason>()->GetNameStringByValue(static_cast<int64>(Reason));
	UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY %s"), *LastGameplayAction);
}

TArray<FString> ANetworkGameplayPlayerController::DescribeGameplay() const
{
	TArray<FString> Lines;
	Lines.Add(TEXT("P pickup | K backpack | G carry/release | H support | Hold J join | X cancel"));
	Lines.Add(FString::Printf(TEXT("NumPad 1-6 slot | M source/destination | Delete drop | F9 snapshot | Selected=%d"), SelectedSlot + 1));
	for (int32 FlatIndex = 0; FlatIndex < 6; ++FlatIndex)
	{
		int32 SlotIndex = 0;
		const USOInventoryComponent* Inventory = ResolveSlot(FlatIndex, SlotIndex);
		const FInventorySlot* Slot = Inventory ? Inventory->GetSlot(SlotIndex) : nullptr;
		Lines.Add(Slot ? FString::Printf(TEXT("%d %s: %s Q=%d R=%d Lock=%s Owner=%d"), FlatIndex + 1,
			FlatIndex < 2 ? TEXT("Pocket") : TEXT("Bag"), *Slot->ItemID.ToString(), Slot->Quantity, Slot->RemainingAmount,
			*StaticEnum<EInventoryLockType>()->GetNameStringByValue(static_cast<int64>(Slot->LockType)),
			IsValid(Slot->LockOwner) ? Slot->LockOwner->GetPlayerId() : -1)
			: FString::Printf(TEXT("%d: unavailable"), FlatIndex + 1));
	}
	const USOMaterialInteractionComponent* Material = GetPawn() ? GetPawn()->FindComponentByClass<USOMaterialInteractionComponent>() : nullptr;
	Lines.Add(FString::Printf(TEXT("Carry=%s Support=%s Join=%d Progress=%.0f%%"),
		*GetNameSafe(Material ? Material->GetCarriedMaterial() : nullptr),
		*GetNameSafe(Material ? Material->GetSupportedMaterial() : nullptr),
		Material && Material->IsJoining(), Material ? Material->GetJoinProgress() * 100.f : 0.f));
	Lines.Add(LastGameplayAction);
	ASOMaterial* NearestMaterial = nullptr;
	float NearestDistance = 600.f;
	if (GetPawn())
	{
		for (TActorIterator<ASOMaterial> It(GetWorld()); It; ++It)
		{
			const float Distance = FVector::Dist(GetPawn()->GetActorLocation(), It->GetActorLocation());
			if (Distance < NearestDistance)
			{
				NearestMaterial = *It;
				NearestDistance = Distance;
			}
		}
	}
	if (NearestMaterial)
	{
		Lines.Add(FString::Printf(TEXT("Nearby %s State=%s Joints=%d CanJoin=%d"),
			*NearestMaterial->GetName(), *StaticEnum<EMaterialState>()->GetNameStringByValue(static_cast<int64>(NearestMaterial->GetState())),
			NearestMaterial->GetJointCount(), NearestMaterial->CanAcceptJoint()));
	}
	return Lines;
}

void ANetworkGameplayPlayerController::NetGameplaySnapshot()
{
	const FString View = HasAuthority() ? TEXT("Server") : TEXT("Client");
	const int32 PlayerId = PlayerState ? PlayerState->GetPlayerId() : -1;
	if (GetPawn())
	{
		const USceneComponent* GrabPoint = GetPawn()->FindComponentByTag<USceneComponent>(TEXT("GrabPoint"));
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Pose View=%s Player=%d Pawn=%s Grab=%s Parent=%s"),
			*View, PlayerId, *GetPawn()->GetActorLocation().ToCompactString(),
			GrabPoint ? *GrabPoint->GetComponentLocation().ToCompactString() : TEXT("None"),
			*GetNameSafe(GrabPoint ? GrabPoint->GetAttachParent() : nullptr));
	}
	for (const FString& Line : DescribeGameplay())
	{
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Snapshot View=%s Player=%d %s"), *View, PlayerId, *Line);
	}
	for (TActorIterator<ASOMaterial> It(GetWorld()); It; ++It)
	{
		FString Ends;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			FVector Location = FVector::ZeroVector;
			const bool bSocket = It->GetEndLocation(Index, Location);
			Ends += FString::Printf(TEXT(" End%d=%d Joined=%d Pos=%s"), Index, bSocket,
				It->HasJoinAtEnd(Index), *Location.ToCompactString());
		}
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Material View=%s Actor=%s State=%s Leader=%s Joints=%d%s"),
			*View, *It->GetName(), *StaticEnum<EMaterialState>()->GetNameStringByValue(static_cast<int64>(It->GetState())),
			*GetNameSafe(It->GetLeader()), It->GetJointCount(), *Ends);
	}
	int32 BondQuantity = 0;
	int32 BondRemaining = 0;
	int32 LockedSlots = 0;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (const ASOPickupItem* Item = Cast<ASOPickupItem>(*It))
		{
			if (Item->GetItemID() == TEXT("Bond"))
			{
				BondQuantity += Item->GetQuantity();
				BondRemaining += Item->GetRemainingAmount();
			}
		}
		if (const USOInventoryComponent* Inventory = It->FindComponentByClass<USOInventoryComponent>())
		{
			for (const FInventorySlot& Slot : Inventory->GetInventorySlots())
			{
				LockedSlots += Slot.IsLocked() ? 1 : 0;
				if (Slot.ItemID == TEXT("Bond"))
				{
					BondQuantity += Slot.Quantity;
					BondRemaining += Slot.RemainingAmount;
				}
			}
		}
	}
	// Client totals are observational: replication may arrive across different frames.
	UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY Totals View=%s BondQ=%d BondR=%d Locks=%d"),
		*View, BondQuantity, BondRemaining, LockedSlots);
}

void ANetworkGameplayPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	RefreshBindings();
	if (bJoinHeld)
	{
		if (!CanRequestGameplay() || !IsInputKeyDown(EKeys::J))
		{
			CancelJoinHold();
		}
		else if (!bCompleteSent && Interaction.IsValid() && Interaction->IsJoining() && Interaction->GetJoinProgress() >= 1.f)
		{
			bCompleteSent = true;
			NetGameplayAction(TEXT("Complete"));
		}
	}
}

void ANetworkGameplayPlayerController::PollGameplay()
{
	RefreshBindings();
	TArray<FString> Lines = DescribeGameplay();
	// Log state transitions, not every progress tick or every frame.
	Lines[8] = Lines[8].Left(Lines[8].Find(TEXT(" Progress=")));
	const FString Snapshot = FString::Join(Lines, TEXT(" | "));
	if (Snapshot != LastSnapshot)
	{
		LastSnapshot = Snapshot;
		NetGameplaySnapshot();
	}
	RunSmoke();
	RunJoinSmoke();
}

void ANetworkGameplayPlayerController::RunJoinSmoke()
{
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	if (!State || State->GetMatchPhase() != ESOMatchPhase::InProgress
		|| !FParse::Param(FCommandLine::Get(), TEXT("NetworkGameplayJoinSmoke")))
	{
		return;
	}
	FString SupportRole = TEXT("Host");
	FParse::Value(FCommandLine::Get(), TEXT("NetworkGameplaySupport="), SupportRole);
	const bool bHostPawn = HasAuthority() && IsLocalController();
	const bool bSupporter = (SupportRole == TEXT("Host")) == bHostPawn;
	// Explicit automation only: arrange real Pawns at the wall, then use normal requests.
	// Each server controller arranges its own Pawn; no gameplay state or inventory is injected.
	if (HasAuthority() && !bSmokePositioned && GetPawn() && State->GetMatchTime() >= 4.f)
	{
		// Stand beside the floor plank; standing on it would make it the movement base.
		const FVector Location = bSupporter ? FVector(180, -100, 100) : FVector(340, 0, 100);
		if (!GetPawn()->TeleportTo(Location, FRotator::ZeroRotator))
		{
			UE_LOG(LogTemp, Error, TEXT("NET_GAMEPLAY FixturePosition failed"));
			return;
		}
		if (ACharacter* TestCharacter = Cast<ACharacter>(GetPawn()))
		{
			TestCharacter->GetCharacterMovement()->StopMovementImmediately();
		}
		ClientSetRotation(FRotator::ZeroRotator, true);
		bSmokePositioned = true;
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY FixturePosition Player=%d Support=%d Location=%s"),
			PlayerState ? PlayerState->GetPlayerId() : -1, bSupporter, *GetPawn()->GetActorLocation().ToCompactString());
	}
	if (!CanRequestGameplay() || SmokeStage > 10 || State->GetMatchTime() < 2.f + SmokeStage * 2.f)
	{
		return;
	}
	switch (SmokeStage)
	{
	case 0:
		if (!bSupporter)
		{
			NetGameplayAction(TEXT("Pickup"));
		}
		break;
	case 2:
		if (bSupporter)
		{
			NetGameplayAction(TEXT("GrabRelease"));
		}
		break;
	case 3:
		if (bSupporter)
		{
			NetGameplayAction(TEXT("Support"));
		}
		break;
	case 4:
	case 6:
		if (!bSupporter)
		{
			NetGameplayAction(TEXT("Begin"));
		}
		break;
	case 5:
		if (!bSupporter)
		{
			NetGameplayAction(TEXT("Cancel"));
		}
		break;
	case 8:
		if (!bSupporter)
		{
			NetGameplayAction(TEXT("Complete"));
		}
		break;
	case 9:
		if (bSupporter)
		{
			NetGameplayAction(TEXT("Support"));
		}
		break;
	case 10:
		NetGameplaySnapshot();
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY JoinSmokeFinished"));
		break;
	}
	++SmokeStage;
}

void ANetworkGameplayPlayerController::RunSmoke()
{
	if (!CanRequestGameplay() || !FParse::Param(FCommandLine::Get(), TEXT("NetworkGameplaySmoke")))
	{
		return;
	}
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	if (State->GetMatchTime() < 2.f + SmokeStage * 2.f || SmokeStage > 5)
	{
		return;
	}
	switch (SmokeStage)
	{
	case 0: NetGameplayAction(TEXT("Pickup")); break;
	case 1:
		if (GetInventory() && GetInventory()->GetSlot(0) && !GetInventory()->GetSlot(0)->IsEmpty())
		{
			NetGameplayAction(TEXT("Equip"));
		}
		break;
	case 2: NetInventoryMove(0, 2); break;
	case 3: NetInventoryDrop(2); break;
	case 4: NetGameplayAction(TEXT("Pickup")); break;
	case 5:
		NetGameplaySnapshot();
		UE_LOG(LogTemp, Display, TEXT("NET_GAMEPLAY SmokeFinished"));
		break;
	}
	++SmokeStage;
}

void ANetworkGameplayPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(GameplayTimer);
	if (Interaction.IsValid())
	{
		Interaction->OnJoinRejected.RemoveDynamic(this, &ThisClass::OnJoinRejected);
	}
	if (GameplayHUD)
	{
		GameplayHUD->RemoveFromParent();
	}
	Super::EndPlay(EndPlayReason);
}

void ANetworkGameplayHUD::DrawHUD()
{
	Super::DrawHUD();
	const ANetworkGameplayPlayerController* PC = Cast<ANetworkGameplayPlayerController>(GetOwningPlayerController());
	if (!PC)
	{
		return;
	}
	float Y = 175.f;
	for (const FString& Line : PC->DescribeGameplay())
	{
		DrawText(Line, FLinearColor::White, 20.f, Y);
		Y += 20.f;
	}
}
