// Fill out your copyright notice in the Description page of Project Settings.


#include "SOMaterialInteractionComponent.h"
#include "SOMaterial.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "../SOInventory/SOInventoryComponent.h"
#include "../SOInventory/SOBackpack.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"

// Sets default values for this component's properties
USOMaterialInteractionComponent::USOMaterialInteractionComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void USOMaterialInteractionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ThisClass, CarriedMaterial, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, JoinProgress, COND_OwnerOnly);
	DOREPLIFETIME(ThisClass, SupportedMaterial);
}

void USOMaterialInteractionComponent::RequestGrab()
{
	ACharacter* Me = GetOwnerCharacter();

	if (!Me || CarriedMaterial)
	{
		return;
	}

	if (SupportedMaterial)
	{
		Server_Grab(SupportedMaterial);
		return;
	}

	ASOMaterial* NearestMaterial = nullptr;
	float NearestDistance = MaxGrabDistance;

	for (TActorIterator<ASOMaterial> It(GetWorld()); It; ++It)
	{
		ASOMaterial* Material = *It;

		EMaterialState State = Material->GetState();
		bool bFree = (State == EMaterialState::Free);
		bool bMySupport = (State == EMaterialState::Supported && Material->GetLeader() == Me);

		if (!bFree && !bMySupport)
		{
			continue;
		}

		float Distance = FVector::Dist(Me->GetActorLocation(), Material->GetActorLocation());

		if (Distance < NearestDistance)
		{
			NearestDistance = Distance;
			NearestMaterial = Material;
		}
	}

	if (NearestMaterial)
	{
		Server_Grab(NearestMaterial);
	}
}

void USOMaterialInteractionComponent::RequestRelease()
{
	if (CarriedMaterial)
	{
		Server_Release();
	}
}

void USOMaterialInteractionComponent::ForceRelease()
{
	ReleaseCarried(true);
}

void USOMaterialInteractionComponent::RequestToggleSupport()
{
	if (SupportedMaterial)
	{
		Server_EndSupport();
	}
	else if (CarriedMaterial)
	{
		Server_BeginSupport();
	}
}

void USOMaterialInteractionComponent::RequestBeginJoin(USOInventoryComponent* Inventory, int32 SlotIndex)
{
	if (CarriedMaterial || bLocalJoinRequested || IsJoining())
	{
		return;
	}

	ASOMaterial* Target = FindJoinTarget();

	if (!Target)
	{
		OnJoinRejected.Broadcast(EJoinRejectReason::NoTarget);
		return;
	}

	bLocalJoinRequested = true;
	Server_BeginJoin(Target, Inventory, SlotIndex);
}

void USOMaterialInteractionComponent::RequestBeginJoinAuto()
{
	USOInventoryComponent* Inventory = nullptr;
	int32 SlotIndex = INDEX_NONE;

	if (!FindJointItemSlot(Inventory, SlotIndex))
	{
		OnJoinRejected.Broadcast(EJoinRejectReason::InvalidItem);
		return;
	}

	RequestBeginJoin(Inventory, SlotIndex);
}

void USOMaterialInteractionComponent::RequestCompleteJoin()
{
	if (bLocalJoinRequested || IsJoining())
	{
		bLocalJoinRequested = false;
		Server_CompleteJoin();
	}
}

void USOMaterialInteractionComponent::RequestCancelJoin()
{
	if (bLocalJoinRequested || IsJoining())
	{
		bLocalJoinRequested = false;
		Server_CancelJoin();
	}
}

float USOMaterialInteractionComponent::GetJoinProgress() const
{
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;

	if (!IsJoining() || !GameState)
	{
		return 0.f;
	}

	const double Elapsed = GameState->GetServerWorldTimeSeconds() - JoinProgress.StartServerTime;
	return FMath::Clamp(static_cast<float>(Elapsed / JoinProgress.HoldTime), 0.f, 1.f);
}

void USOMaterialInteractionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() && GetOwner()->HasAuthority() &&
		(EndPlayReason == EEndPlayReason::Destroyed || EndPlayReason == EEndPlayReason::RemovedFromWorld))
	{
		CancelJoin();
		EndSupport();
		ReleaseCarried(true);
	}

	Super::EndPlay(EndPlayReason);
}

void USOMaterialInteractionComponent::Server_Grab_Implementation(ASOMaterial* Material)
{
	TryGrab(Material);
}

void USOMaterialInteractionComponent::Server_Release_Implementation()
{
	ReleaseCarried(false);
}

void USOMaterialInteractionComponent::TryGrab(ASOMaterial* Material)
{
	ACharacter* Me = GetOwnerCharacter();

	if (!GetOwner()->HasAuthority() || !Me || ! IsValid(Material))
	{
		return;
	}

	if (CarriedMaterial)
	{
		return;
	}

	if (SupportedMaterial && SupportedMaterial != Material)
	{
		return;
	}

	float Distance = FVector::Dist(Me->GetActorLocation(), Material->GetActorLocation());

	if (Distance > MaxGrabDistance)
	{
		return;
	}

	EMaterialState State = Material->GetState();
	bool bFree = (State == EMaterialState::Free);
	bool bMySupport = (State == EMaterialState::Supported && Material->GetLeader() == Me);

	if (!bFree && !bMySupport)
	{
		return;
	}

	Material->SetState(EMaterialState::Carried, Me);

	if (Material->GetState() != EMaterialState::Carried || Material->GetLeader() != Me)
	{
		return;
	}

	CarriedMaterial = Material;

	if (SupportedMaterial == Material)
	{
		GetWorld()->GetTimerManager().ClearTimer(SupportCheckTimer);
		SupportedMaterial = nullptr;
		NotifySupportChanged();
	}
}

void USOMaterialInteractionComponent::ReleaseCarried(bool bForced)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	ASOMaterial* Material = CarriedMaterial.Get();
	ACharacter* Character = GetOwnerCharacter();

	if (!IsValid(Material) || Material->GetState() != EMaterialState::Carried ||
		Material->GetLeader() != Character || Material->TryRelease(Character, bForced))
	{
		CarriedMaterial = nullptr;
	}
}

void USOMaterialInteractionComponent::Server_BeginSupport_Implementation()
{
	BeginSupport();
}

void USOMaterialInteractionComponent::Server_EndSupport_Implementation()
{
	EndSupport();
}

ACharacter* USOMaterialInteractionComponent::GetOwnerCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}

void USOMaterialInteractionComponent::BeginSupport()
{
	ACharacter* Me = GetOwnerCharacter();

	if (!GetOwner()->HasAuthority() || !Me || SupportedMaterial)
	{
		return;
	}

	ASOMaterial* Material = CarriedMaterial.Get();

	if (!IsValid(Material) || !Material->BeginSupport(Me))
	{
		return;
	}

	CarriedMaterial = nullptr;
	SupportedMaterial = Material;
	SupportStartLocation = Me->GetActorLocation();

	GetWorld()->GetTimerManager().SetTimer(
		SupportCheckTimer,
		this,
		&ThisClass::CheckSupportMove,
		SupportCheckInterval,
		true
	);

	NotifySupportChanged();
}

void USOMaterialInteractionComponent::EndSupport()
{
	if (!GetWorld() || !GetOwner()->HasAuthority() || !SupportedMaterial)
	{
		return;
	}

	GetWorld()->GetTimerManager().ClearTimer(SupportCheckTimer);

	ASOMaterial* Material = SupportedMaterial.Get();

	if (IsValid(Material))
	{
		Material->EndSupport(GetOwnerCharacter());
	}

	SupportedMaterial = nullptr;
	NotifySupportChanged();
}

void USOMaterialInteractionComponent::CheckSupportMove()
{
	ACharacter* Me = GetOwnerCharacter();
	ASOMaterial* Material = SupportedMaterial.Get();

	if (!Me || !IsValid(Material) || Material->GetState() != EMaterialState::Supported || Material->GetLeader() != Me)
	{
		EndSupport();
		return;
	}

	if (FVector::DistSquared(Me->GetActorLocation(), SupportStartLocation) > FMath::Square(MaxSupportMoveDistance))
	{
		EndSupport();
	}
}

void USOMaterialInteractionComponent::NotifySupportChanged()
{
	OnSupportChanged.Broadcast(SupportedMaterial != nullptr);
}

void USOMaterialInteractionComponent::OnRep_SupportedMaterial()
{
	NotifySupportChanged();
}

void USOMaterialInteractionComponent::Server_BeginJoin_Implementation(ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex)
{
	BeginJoin(Material, Inventory, SlotIndex);
}

void USOMaterialInteractionComponent::Server_CompleteJoin_Implementation()
{
	CompleteJoin();
}

void USOMaterialInteractionComponent::Server_CancelJoin_Implementation()
{
	CancelJoin();
}

void USOMaterialInteractionComponent::Client_JoinRejected_Implementation(EJoinRejectReason Reason)
{
	bLocalJoinRequested = false;
	OnJoinRejected.Broadcast(Reason);
}

void USOMaterialInteractionComponent::BeginJoin(ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex)
{
	ACharacter* Me = GetOwnerCharacter();
	APlayerState* MyState = GetOwnerPlayerState();
	USOInventoryComponent* MyInventory = GetOwnerInventory();

	if (!GetOwner() -> HasAuthority() || !Me || !MyState || !MyInventory)
	{
		return;
	}

	if (JoinMaterial.IsValid() || CarriedMaterial)
	{
		RejectJoin(EJoinRejectReason::Busy);
		return;
	}

	if (!IsValid(Material) || Material->GetState() != EMaterialState::Supported)
	{
		RejectJoin(EJoinRejectReason::NotSupported);
		return;
	}

	if (!MyInventory->CanAccessInventory(Inventory))
	{
		RejectJoin(EJoinRejectReason::InvalidItem);
		return;
	}

	const FInventorySlot* Slot = Inventory->GetSlot(SlotIndex);
	const FSOItemData* ItemData = Slot ? Inventory->FindItemData(Slot->ItemID) : nullptr;

	if (!Slot || Slot ->IsEmpty() || !ItemData || !ItemData->bIsJointItem)
	{
		RejectJoin(EJoinRejectReason::InvalidItem);
		return;
	}

	if (!Inventory->CanConsumeForJoint(SlotIndex))
	{
		RejectJoin(EJoinRejectReason::NotEnough);
		return;
	}

	const int32 EndIndex = FindJoinEnd(Material);

	if (EndIndex == INDEX_NONE)
	{
		RejectJoin(EJoinRejectReason::NoSurface);
		return;
	}

	if (!Inventory->TryLockSlot(SlotIndex, EInventoryLockType::Work, MyState))
	{
		RejectJoin(EJoinRejectReason::SlotBusy);
		return;
	}

	JoinMaterial = Material;
	JoinInventory = Inventory;
	JoinSlotIndex = SlotIndex;
	JoinEndIndex = EndIndex;
	JoinStartTime = GetWorld()->GetTimeSeconds();

	const AGameStateBase* GameState = GetWorld()->GetGameState();
	JoinProgress.HoldTime = ItemData->JoinHoldTime;
	JoinProgress.StartServerTime = GameState ? GameState->GetServerWorldTimeSeconds() : JoinStartTime;

	NotifyJoinProgressChanged();
}

void USOMaterialInteractionComponent::CompleteJoin()
{
	if (!GetOwner()->HasAuthority() || !JoinInventory.IsValid())
	{
		return;
	}

	ACharacter* Me = GetOwnerCharacter();
	APlayerState* MyState = GetOwnerPlayerState();
	ASOMaterial* Material = JoinMaterial.Get();
	USOInventoryComponent* Inventory = JoinInventory.Get();

	const double Elapsed = GetWorld()->GetTimeSeconds() - JoinStartTime;

	if (Elapsed + JoinTimeTolerance < JoinProgress.HoldTime)
	{
		RejectJoin(EJoinRejectReason::TooEarly);
		ClearJoin();
		return;
	}

	const FInventorySlot* Slot = Inventory->GetSlot(JoinSlotIndex);
	const bool bSlotOk = Slot && Slot->LockType == EInventoryLockType::Work && Slot->LockOwner == MyState;

	if (!Me || !IsValid(Material) || Material->GetState() != EMaterialState::Supported || !bSlotOk)
	{
		RejectJoin(EJoinRejectReason::Interrupted);
		ClearJoin();
		return;
	}

	FVector EndLocation;
	UPrimitiveComponent* Surface = nullptr;

	const bool bEndOk = !Material->HasJoinAtEnd(JoinEndIndex) &&
		Material->GetEndLocation(JoinEndIndex, EndLocation) &&
		FVector::Dist(Me->GetActorLocation(), EndLocation) <= MaxJoinDistance &&
		Material->FindJointSurface(JoinEndIndex, Surface);

	if (!bEndOk)
	{
		RejectJoin(EJoinRejectReason::NoSurface);
		ClearJoin();
		return;
	}

	const FName ItemID = Slot->ItemID;
	const FSOItemData* ItemData = Inventory->FindItemData(ItemID);

	if (!ItemData || !Inventory->ConsumeForJoint(JoinSlotIndex))
	{
		RejectJoin(EJoinRejectReason::NotEnough);
		ClearJoin();
		return;
	}

	Material->AddJoint(JoinEndIndex, ItemID, ItemData->JointMaxDurability, ItemData->bUnbreakable, Surface);
	ClearJoin();
}

void USOMaterialInteractionComponent::CancelJoin()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !JoinInventory.IsValid())
	{
		return;
	}

	ClearJoin();
}

void USOMaterialInteractionComponent::ClearJoin()
{
	if (USOInventoryComponent* Inventory = JoinInventory.Get())
	{
		Inventory->UnlockSlot(JoinSlotIndex, GetOwnerPlayerState());
	}

	JoinMaterial.Reset();
	JoinInventory.Reset();
	JoinSlotIndex = INDEX_NONE;
	JoinEndIndex = INDEX_NONE;
	JoinStartTime = 0.0;
	JoinProgress = FSOJoinProgress();

	NotifyJoinProgressChanged();
}

void USOMaterialInteractionComponent::RejectJoin(EJoinRejectReason Reason)
{
	Client_JoinRejected(Reason);
}

void USOMaterialInteractionComponent::NotifyJoinProgressChanged()
{
	OnJoinProgressChanged.Broadcast();
}

ASOMaterial* USOMaterialInteractionComponent::FindJoinTarget() const
{
	ACharacter* Me = GetOwnerCharacter();

	if (!Me)
	{
		return nullptr;
	}

	ASOMaterial* Nearest = nullptr;
	float NearestDistance = MaxJoinDistance;

	for (TActorIterator<ASOMaterial> It(GetWorld()); It; ++It)
	{
		ASOMaterial* Material = *It;

		if (Material->GetState() != EMaterialState::Supported)
		{
			continue;
		}

		for (int32 EndIndex = 0; EndIndex < 2; ++EndIndex)
		{
			FVector EndLocation;

			if (!Material->GetEndLocation(EndIndex, EndLocation))
			{
				continue;
			}

			float Distance = FVector::Dist(Me->GetActorLocation(), EndLocation);

			if (Distance < NearestDistance)
			{
				NearestDistance = Distance;
				Nearest = Material;
			}
		}
	}
	return Nearest;
}

int32 USOMaterialInteractionComponent::FindJoinEnd(ASOMaterial* Material) const
{
	ACharacter* Me = GetOwnerCharacter();

	if (!Me || !IsValid(Material))
	{
		return INDEX_NONE;
	}

	int32 BestEnd = INDEX_NONE;
	float BestDistance = MaxJoinDistance;

	for (int32 EndIndex = 0; EndIndex < 2; ++EndIndex)
	{
		FVector EndLocation;
		UPrimitiveComponent* Surface = nullptr;

		if (Material->HasJoinAtEnd(EndIndex) || !Material->GetEndLocation(EndIndex, EndLocation))
		{
			continue;
		}

		float Distance = FVector::Dist(Me->GetActorLocation(), EndLocation);

		if (Distance <= BestDistance && Material ->FindJointSurface(EndIndex, Surface))
		{
			BestDistance = Distance;
			BestEnd = EndIndex;
		}
	}
	return BestEnd;
}

bool USOMaterialInteractionComponent::FindJointItemSlot(USOInventoryComponent*& OutInventory, int32& OutSlotIndex) const
{
	USOInventoryComponent* MyInventory = GetOwnerInventory();

	if (!MyInventory)
	{
		return false;
	}

	TArray<USOInventoryComponent*> MyInventories;
	MyInventories.Add(MyInventory);

	if (ASOBackpack* Backpack = MyInventory->GetEquippedBackpack())
	{
		MyInventories.Add(Backpack->GetInventoryComponent());
	}

	for (USOInventoryComponent* Inventory : MyInventories)
	{
		if (!Inventory)
		{
			continue;
		}
		const TArray<FInventorySlot>& Slots = Inventory->GetInventorySlots();

		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			if (!Slots[Index].IsLocked() && Inventory->CanConsumeForJoint(Index))
			{
				OutInventory = Inventory;
				OutSlotIndex = Index;
				return true;
			}
		}
	}
	return false;
}

USOInventoryComponent* USOMaterialInteractionComponent::GetOwnerInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USOInventoryComponent>() : nullptr;
}

APlayerState* USOMaterialInteractionComponent::GetOwnerPlayerState() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn ? Pawn->GetPlayerState() : nullptr;
}

void USOMaterialInteractionComponent::OnRep_JoinProgress()
{
	NotifyJoinProgressChanged();
}

