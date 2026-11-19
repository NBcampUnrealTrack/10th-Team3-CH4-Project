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
#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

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
	DOREPLIFETIME_CONDITION(ThisClass, bSupportReachWarning, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, DismantleProgress, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, bDismantleWillBreak, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, DismantleCollapseCount, COND_OwnerOnly);
}

void USOMaterialInteractionComponent::RequestGrab()
{
	TryRequestGrab();
}

// RequestGrab과 같지만, 서버에 잡기 요청을 실제로 보냈는지 돌려준다.
// 캐릭터가 E 한 키로 "잡기 → 안 되면 접합"을 고를 때 사용한다.
bool USOMaterialInteractionComponent::TryRequestGrab()
{
	ACharacter* Me = GetOwnerCharacter();
	const APlayerController* Controller =
		IsValid(Me) ? Cast<APlayerController>(Me->GetController()) : nullptr;

	if (!Controller || !Controller->IsLocalController())
	{
		return false;
	}

	if (SupportedMaterial)
	{
		// 지지 중에는 서버가 기존 잡기 지점을 그대로 사용한다.
		Server_Grab(SupportedMaterial.Get(), FVector_NetQuantize10(FVector::ZeroVector));
		return true;
	}

	if (MaxGrabDistance <= 0.f)
	{
		return false;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

	// 최종 사거리는 캐릭터 위치 기준이므로 카메라 오프셋만큼 선을 연장한다.
	const double TraceLength = static_cast<double>(MaxGrabDistance) +
		FVector::Dist(ViewLocation, Me->GetActorLocation());

	FHitResult Hit;
	if (!TraceGrabSurface(
		ViewLocation, ViewLocation + ViewRotation.Vector() * TraceLength, Hit))
	{
		return false;
	}

	ASOMaterial* Material = Cast<ASOMaterial>(Hit.GetActor());
	if (!IsValid(Material) || Material->GetState() != EMaterialState::Free ||
		Hit.GetComponent() != Material->GetRootComponent() ||
		!IsGrabPointInRange(*Me, Hit.ImpactPoint))
	{
		return false;
	}

	const FVector LocalPoint =
		Material->GetActorTransform().InverseTransformPosition(Hit.ImpactPoint);
	Server_Grab(Material, FVector_NetQuantize10(LocalPoint));
	return true;
}

bool USOMaterialInteractionComponent::IsGrabPointInRange(
	const ACharacter& Character, const FVector& Point) const
{
	return MaxGrabDistance > 0.f &&
		FVector::DistSquared(Character.GetActorLocation(), Point) <
		FMath::Square(static_cast<double>(MaxGrabDistance));
}

bool USOMaterialInteractionComponent::TraceGrabSurface(
	const FVector& Start, const FVector& End, FHitResult& OutHit) const
{
	UWorld* World = GetWorld();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(MaterialGrab), false, GetOwner());
	return World && World->LineTraceSingleByChannel(
		OutHit, Start, End, ECC_Visibility, Params);
}

void USOMaterialInteractionComponent::RequestRelease()
{
	if (ACharacter* Me = GetOwnerCharacter(); Me && Me->IsLocallyControlled())
	{
		GetWorld()->GetTimerManager().ClearTimer(CarryLookTimer);
		PendingCarryLook = FVector2D::ZeroVector;
		PendingCarryLookMaterial.Reset();

		Server_Release();
	}
}

void USOMaterialInteractionComponent::ForceRelease()
{
	ReleaseCarried(true);
}

void USOMaterialInteractionComponent::RequestToggleSupport()
{
	if (ACharacter* Me = GetOwnerCharacter(); Me && Me->IsLocallyControlled())
	{
		GetWorld()->GetTimerManager().ClearTimer(CarryLookTimer);
		PendingCarryLook = FVector2D::ZeroVector;
		PendingCarryLookMaterial.Reset();

		Server_ToggleSupport();
	}
}

void USOMaterialInteractionComponent::RequestSetSupportHeld(bool bHeld)
{
	if (ACharacter* Me = GetOwnerCharacter(); Me && Me->IsLocallyControlled())
	{
		if (bHeld)
		{
			GetWorld()->GetTimerManager().ClearTimer(CarryLookTimer);
			PendingCarryLook = FVector2D::ZeroVector;
			PendingCarryLookMaterial.Reset();
		}
		Server_SetSupportHeld(bHeld);
	}
}

void USOMaterialInteractionComponent::Server_SetSupportHeld_Implementation(bool bHeld)
{
	if (bHeld)
	{
		if (CarriedMaterial && !SupportedMaterial)
		{
			BeginSupport();
		}
		return;
	}

	ASOMaterial* Material = SupportedMaterial.Get();
	if (!IsValid(Material) || Material->GetState() != EMaterialState::Supported || Material->GetLeader() != GetOwnerCharacter())
	{
		return;
	}

	// 고정점이 없고 위에 아무도 없으면 다시 든다. 그 외에는 손만 놓는다 (위에 선 사람은 판자와 함께 떨어진다)
	if (Material->GetJointCount() == 0 && !Material->HasRider())
	{
		TryGrab(Material);
		if (CarriedMaterial.Get() == Material)
		{
			return;
		}
	}
	EndSupport();
}

bool USOMaterialInteractionComponent::HandleCarryLookInput(
	float MouseX, float MouseY, bool bRotateKeyDown)
{
	ACharacter* Me = GetOwnerCharacter();
	ASOMaterial* Material = CarriedMaterial.Get();

	if (!bRotateKeyDown || !Me || !Me->IsLocallyControlled() ||
		!IsValid(Material) || Material->GetState() != EMaterialState::Carried)
	{
		return false;
	}

	if (!FMath::IsFinite(MouseX) || !FMath::IsFinite(MouseY) ||
		(FMath::IsNearlyZero(MouseX) && FMath::IsNearlyZero(MouseY)))
	{
		return true;
	}

	if (PendingCarryLookMaterial.Get() != Material)
	{
		PendingCarryLook = FVector2D::ZeroVector;
		PendingCarryLookMaterial = Material;
	}

	constexpr float DegreesPerMouseUnit = 0.35f;
	PendingCarryLook += FVector2D(MouseX, MouseY) * DegreesPerMouseUnit;

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (!Timers.IsTimerActive(CarryLookTimer))
	{
		Timers.SetTimer(
			CarryLookTimer, this,
			&USOMaterialInteractionComponent::FlushCarryLookInput,
			1.f / 30.f, false);
	}

	return true;
}

void USOMaterialInteractionComponent::AddCarryYawInput(float YawDegrees)
{
	ACharacter* Me = GetOwnerCharacter();
	ASOMaterial* Material = CarriedMaterial.Get();
	if (!Me || !Me->IsLocallyControlled() || !IsValid(Material) ||
		Material->GetState() != EMaterialState::Carried || !FMath::IsFinite(YawDegrees) || FMath::IsNearlyZero(YawDegrees))
	{
		return;
	}

	if (PendingCarryLookMaterial.Get() != Material)
	{
		PendingCarryLook = FVector2D::ZeroVector;
		PendingCarryLookMaterial = Material;
	}
	PendingCarryLook.X += YawDegrees;

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (!Timers.IsTimerActive(CarryLookTimer))
	{
		Timers.SetTimer(
			CarryLookTimer, this,
			&USOMaterialInteractionComponent::FlushCarryLookInput,
			1.f / 30.f, false);
	}
}

void USOMaterialInteractionComponent::FlushCarryLookInput()
{
	ASOMaterial* Material = PendingCarryLookMaterial.Get();
	const FVector2D Look = PendingCarryLook;
	PendingCarryLook = FVector2D::ZeroVector;
	PendingCarryLookMaterial.Reset();

	if (IsValid(Material) && Material == CarriedMaterial.Get())
	{
		Server_RotateCarry(
			Material, static_cast<float>(Look.X), static_cast<float>(Look.Y));
	}
}

void USOMaterialInteractionComponent::Server_RotateCarry_Implementation(
	ASOMaterial* Material, float YawDegrees, float PitchDegrees)
{
	ACharacter* Me = GetOwnerCharacter();
	if (Me && IsValid(Material) && Material == CarriedMaterial.Get())
	{
		Material->RotateCarryTarget(*Me, YawDegrees, PitchDegrees);
	}
}

void USOMaterialInteractionComponent::RequestAdjustCarryDistance(float DeltaCm)
{
	ACharacter* Me = GetOwnerCharacter();
	ASOMaterial* Material = CarriedMaterial.Get();
	if (!Me || !Me->IsLocallyControlled() || !IsValid(Material) ||
		FMath::IsNearlyZero(DeltaCm) || !FMath::IsFinite(DeltaCm))
	{
		return;
	}

	Server_AdjustCarryDistance(Material, DeltaCm);
}

void USOMaterialInteractionComponent::RequestReleaseSupport()
{
	if (ACharacter* Me = GetOwnerCharacter(); Me && Me->IsLocallyControlled() && SupportedMaterial)
	{
		Server_ReleaseSupport();
	}
}

void USOMaterialInteractionComponent::Server_ReleaseSupport_Implementation()
{
	// 지지만 풀고 다시 들지는 않는다. 판자는 고정점(본드·못)이 있으면 그대로, 없으면 Free(물리)로 떨어진다
	if (SupportedMaterial)
	{
		EndSupport();
	}
}

void USOMaterialInteractionComponent::DropForWave(ASOMaterial* Material)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Material)
	{
		return;
	}

	// 받치고 있던 판자: 지지만 풀린다 (고정점이 있으면 그 상태로, 없으면 Free로 떨어진다)
	if (SupportedMaterial.Get() == Material)
	{
		EndSupport();
	}

	// 들고 있던 판자: 강제로 놓친다 (놓을 자리가 막혔으면 놓기 대기로 들어간다)
	if (CarriedMaterial.Get() == Material)
	{
		ReleaseCarried(true);
	}
}

void USOMaterialInteractionComponent::NotifyMaterialJoined(ASOMaterial* Material)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Material)
	{
		return;
	}

	if (SupportedMaterial.Get() == Material)
	{
		EndSupport();
	}

	// 들고 있던 판자가 고정되면 손에서 빠진다 (판자 상태는 이미 Cantilever/Joined)
	if (CarriedMaterial.Get() == Material)
	{
		CarriedMaterial = nullptr;
	}
}

void USOMaterialInteractionComponent::Server_AdjustCarryDistance_Implementation(
	ASOMaterial* Material, float DeltaCm)
{
	ACharacter* Me = GetOwnerCharacter();
	if (Me && IsValid(Material) && Material == CarriedMaterial.Get())
	{
		Material->AdjustCarryDistance(*Me, DeltaCm);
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

	ACharacter* Me = GetOwnerCharacter();

	const APlayerController* Controller =Me ? Cast<APlayerController>(Me->GetController()) : nullptr;

	if (!Controller || !Controller->IsLocalController())
	{
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);

	FHitResult FaceHit;

	if (!TraceGrabSurface(
		ViewLocation,
		ViewLocation + ViewRotation.Vector() * MaxJoinDistance,
		FaceHit) ||
		!IsValid(FaceHit.GetComponent()))
	{
		OnJoinRejected.Broadcast(EJoinRejectReason::NoSurface);
		return;
	}

	bLocalJoinRequested = true;

	Server_BeginJoin(
		Target, Inventory, SlotIndex, FaceHit.GetComponent(),
		FaceHit.ImpactPoint, FaceHit.ImpactNormal);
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
		ClearDismantle();
	}

	Super::EndPlay(EndPlayReason);
}

void USOMaterialInteractionComponent::Server_Grab_Implementation(
	ASOMaterial* Material, FVector_NetQuantize10 RequestedLocalPoint)
{
	const FVector LocalPoint = RequestedLocalPoint;
	TryGrab(Material, &LocalPoint);
}

void USOMaterialInteractionComponent::Server_Release_Implementation()
{
	ReleaseCarried(true);
}

void USOMaterialInteractionComponent::TryGrab(
	ASOMaterial* Material, const FVector* RequestedLocalPoint)
{
	ACharacter* Me = GetOwnerCharacter();
	if (!IsValid(Me) || !Me->HasAuthority() ||
		!IsValid(Material) || CarriedMaterial)
	{
		return;
	}

	if (SupportedMaterial)
	{
		float ReachRatio = 0.f;
		if (SupportedMaterial.Get() != Material ||
			Material->GetState() != EMaterialState::Supported ||
			Material->GetLeader() != Me ||
			!Material->TryGetSupporReachRatio(Me, MaxSupportMoveDistance, ReachRatio) ||
			ReachRatio > 1.f)
		{
			return;
		}

		Material->SetState(EMaterialState::Carried, Me);
		if (Material->GetState() != EMaterialState::Carried ||
			Material->GetLeader() != Me)
		{
			if (Material->HasRider())
			{
				Client_SupportResumeBlockedByRider();
			}
			return;
		}

		CarriedMaterial = Material;
		GetWorld()->GetTimerManager().ClearTimer(SupportCheckTimer);
		SupportedMaterial = nullptr;
		SetSupportReachWarning(false);
		NotifySupportChanged();
		return;
	}

	if (!RequestedLocalPoint || RequestedLocalPoint->ContainsNaN() ||
		Material->GetState() != EMaterialState::Free)
	{
		return;
	}

	// 위에 사람이 서 있는 판자는 들 수 없다 (들면 그 사람이 판자를 뚫고 떨어진다)
	if (Material->HasRider())
	{
		Client_SupportResumeBlockedByRider();
		return;
	}

	const FTransform MaterialTransform = Material->GetActorTransform();
	const FVector RequestedWorldPoint =
		MaterialTransform.TransformPosition(*RequestedLocalPoint);

	if (!IsGrabPointInRange(*Me, RequestedWorldPoint))
	{
		return;
	}

	const FVector ViewStart = Me->GetPawnViewLocation();
	const FVector Direction = (RequestedWorldPoint - ViewStart).GetSafeNormal();

	// 클라이언트 시점과 서버 조준 갱신 사이에 생길 수 있는 차이를 허용한다.
	constexpr double MinAimDot = 0.7071;
	constexpr double SurfaceTolerance = 12.0;

	if (Direction.IsNearlyZero() ||
		FVector::DotProduct(Me->GetBaseAimRotation().Vector(), Direction) < MinAimDot)
	{
		return;
	}

	FHitResult ServerHit;
	if (!TraceGrabSurface(
		ViewStart, RequestedWorldPoint + Direction * SurfaceTolerance, ServerHit) ||
		ServerHit.GetActor() != Material ||
		ServerHit.GetComponent() != Material->GetRootComponent() ||
		FVector::DistSquared(ServerHit.ImpactPoint, RequestedWorldPoint) >
		FMath::Square(SurfaceTolerance) ||
		!IsGrabPointInRange(*Me, ServerHit.ImpactPoint))
	{
		return;
	}

	const FVector ConfirmedLocalPoint =
		MaterialTransform.InverseTransformPosition(ServerHit.ImpactPoint);

	if (Material->TryBeginCarryAt(Me, ConfirmedLocalPoint))
	{
		CarriedMaterial = Material;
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

void USOMaterialInteractionComponent::Server_ToggleSupport_Implementation()
{
	if (SupportedMaterial)
	{
		TryResumeFromSupport();
	}
	else if (CarriedMaterial)
	{
		BeginSupport();
	}
}

void USOMaterialInteractionComponent::TryResumeFromSupport()
{
	ASOMaterial* Material = SupportedMaterial.Get();

	if (!IsValid(Material) || Material->GetState() != EMaterialState::Supported || Material->GetLeader() != GetOwnerCharacter())
	{
		return;
	}

	if (Material->GetJointCount() == 0)
	{
		TryGrab(Material);
		return;
	}

	if (Material->HasRider())
	{
		Client_SupportResumeBlockedByRider();
		return;
	}

	EndSupport();
}

ACharacter* USOMaterialInteractionComponent::GetOwnerCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}

void USOMaterialInteractionComponent::BeginSupport()
{
	ACharacter* Me = GetOwnerCharacter();
	ASOMaterial* Material = CarriedMaterial.Get();
	float ReachRatio = 0.f;

	if (!IsValid(Me) || !Me->HasAuthority() || SupportedMaterial ||
		!IsValid(Material) ||
		!Material->TryGetSupporReachRatio(
			Me, MaxSupportMoveDistance, ReachRatio) ||
		ReachRatio > 1.f || !Material->BeginSupport(Me))
	{
		return;
	}

	CarriedMaterial = nullptr;
	SupportedMaterial = Material;

	GetWorld()->GetTimerManager().SetTimer(
		SupportCheckTimer,
		this,
		&ThisClass::CheckSupportMove,
		FMath::Max(SupportCheckInterval, 0.05f),
		true);

	NotifySupportChanged();

	SetSupportReachWarning(ReachRatio >= SupportReachWarningRatio);
}

void USOMaterialInteractionComponent::EndSupport()
{
	UWorld* World = GetWorld();
	AActor* Owner = GetOwner();

	if (!World || !Owner || !Owner->HasAuthority())
	{
		return;
	}

	World->GetTimerManager().ClearTimer(SupportCheckTimer);

	ASOMaterial* Material = SupportedMaterial.Get();
	const bool bHadSupport = Material != nullptr;

	if (IsValid(Material))
	{
		Material->EndSupport(GetOwnerCharacter());
	}

	SupportedMaterial = nullptr;
	SetSupportReachWarning(false);

	if (bHadSupport)
	{
		NotifySupportChanged();
	}
}

void USOMaterialInteractionComponent::CheckSupportMove()
{
	ACharacter* Me = GetOwnerCharacter();
	ASOMaterial* Material = SupportedMaterial.Get();
	float ReachRatio = 0.f;

	if (!IsValid(Me) || !IsValid(Material) || Material->GetState() != EMaterialState::Supported || Material->GetLeader() != Me
		|| !Material->TryGetSupporReachRatio(Me, MaxSupportMoveDistance, ReachRatio) || ReachRatio > 1.f
		)
	{
		EndSupport();
		return;
	}

	const float Threshold = bSupportReachWarning ? FMath::Max(0.f, SupportReachWarningRatio - 0.05f) : SupportReachWarningRatio;

	SetSupportReachWarning(ReachRatio >= Threshold);
}

void USOMaterialInteractionComponent::NotifySupportChanged()
{
	OnSupportChanged.Broadcast(SupportedMaterial != nullptr);
}

void USOMaterialInteractionComponent::OnRep_SupportReachWarning()
{
	OnSupportReachWarningChanged.Broadcast(bSupportReachWarning);
}

void USOMaterialInteractionComponent::Client_SupportResumeBlockedByRider_Implementation()
{
	OnSupportResumeBlockedByRider.Broadcast();
}

void USOMaterialInteractionComponent::SetSupportReachWarning(bool bNewWarning)
{
	if (bSupportReachWarning == bNewWarning)
	{
		return;
	}

	bSupportReachWarning = bNewWarning;

	if (ACharacter* Me = GetOwnerCharacter(); Me && Me->IsLocallyControlled())
	{
		OnRep_SupportedMaterial();
	}
}

void USOMaterialInteractionComponent::OnRep_SupportedMaterial()
{
	NotifySupportChanged();
}

void USOMaterialInteractionComponent::Server_BeginJoin_Implementation(
	ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex,
	UPrimitiveComponent* Surface, FVector AimPoint, FVector AimNormal)
{
	BeginJoin(Material, Inventory, SlotIndex, Surface, AimPoint, AimNormal);
}

void USOMaterialInteractionComponent::Server_CompleteJoin_Implementation()
{
	CompleteJoin();
}

void USOMaterialInteractionComponent::Server_CancelJoin_Implementation()
{
	CancelJoin();
}

#pragma region Dismantle
ASOMaterial* USOMaterialInteractionComponent::FindDismantleTarget() const
{
	ACharacter* Me = GetOwnerCharacter();
	const AController* Controller = IsValid(Me) ? Me->GetController() : nullptr;
	if (!Controller || MaxGrabDistance <= 0.f)
	{
		return nullptr;
	}

	// 잡기와 같은 조준·사거리 (화면 중앙, 캐릭터에서 MaxGrabDistance 안)
	FVector ViewLocation;
	FRotator ViewRotation;
	Controller->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const double TraceLength = static_cast<double>(MaxGrabDistance) + FVector::Dist(ViewLocation, Me->GetActorLocation());

	FHitResult Hit;
	if (!TraceGrabSurface(ViewLocation, ViewLocation + ViewRotation.Vector() * TraceLength, Hit))
	{
		return nullptr;
	}

	ASOMaterial* Material = Cast<ASOMaterial>(Hit.GetActor());
	return IsValid(Material) && Material->IsDismantleTarget() && IsGrabPointInRange(*Me, Hit.ImpactPoint)
		? Material : nullptr;
}

bool USOMaterialInteractionComponent::TryRequestBeginDismantle()
{
	const ACharacter* Me = GetOwnerCharacter();
	if (!Me || !Me->IsLocallyControlled() || CarriedMaterial || IsDismantling())
	{
		return false;
	}

	ASOMaterial* Target = FindDismantleTarget();
	if (!Target)
	{
		return false;
	}

	Server_BeginDismantle(Target);
	return true;
}

void USOMaterialInteractionComponent::RequestCancelDismantle()
{
	const ACharacter* Me = GetOwnerCharacter();
	if (Me && Me->IsLocallyControlled())
	{
		Server_CancelDismantle();
	}
}

float USOMaterialInteractionComponent::GetDismantleProgress() const
{
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!IsDismantling() || !GameState)
	{
		return 0.f;
	}

	const double Elapsed = GameState->GetServerWorldTimeSeconds() - DismantleProgress.StartServerTime;
	return FMath::Clamp(static_cast<float>(Elapsed / DismantleProgress.HoldTime), 0.f, 1.f);
}

bool USOMaterialInteractionComponent::IsDismantleStillValid(const ASOMaterial* Material) const
{
	ACharacter* Me = GetOwnerCharacter();
	if (!IsValid(Me) || !IsValid(Material) || !Material->IsDismantleTarget())
	{
		return false;
	}

	// 서버도 클라이언트 카메라 위치를 알고 있으므로 같은 조준 검사를 한다 (시선을 돌리거나 멀어지면 취소)
	return FindDismantleTarget() == Material;
}

void USOMaterialInteractionComponent::Server_BeginDismantle_Implementation(ASOMaterial* Material)
{
	if (IsDismantling() || CarriedMaterial || !IsDismantleStillValid(Material))
	{
		return;
	}

	// 판자 위에 사람이 있어도 해체할 수 있다 (같이 떨어진다). 같이 떨어질 판자 수만 HUD에 알려 준다
	DismantleMaterial = Material;
	bDismantleWillBreak = Material->WillBreakOnDismantle();
	DismantleCollapseCount = ComputeDismantleCollapseCount(Material);
	DismantleProgress.HoldTime = DismantleHoldTime;
	// 클라이언트 게이지가 GetServerWorldTimeSeconds 기준으로 계산하므로 같은 시계를 쓴다
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	DismantleProgress.StartServerTime = GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.SetTimer(DismantleCompleteTimer, this, &ThisClass::CompleteDismantle, DismantleHoldTime, false);
	Timers.SetTimer(DismantleCheckTimer, this, &ThisClass::CheckDismantle, 0.2f, true);
}

void USOMaterialInteractionComponent::Server_CancelDismantle_Implementation()
{
	ClearDismantle();
}

void USOMaterialInteractionComponent::CheckDismantle()
{
	const ASOMaterial* Material = DismantleMaterial.Get();
	if (!IsDismantleStillValid(Material))
	{
		ClearDismantle();
		Client_JoinRejected(EJoinRejectReason::Interrupted);
		return;
	}

	// 진행 중에도 구조가 바뀔 수 있으므로 (다른 판자가 붙는 등) 같이 떨어질 판자 수를 다시 계산한다
	DismantleCollapseCount = ComputeDismantleCollapseCount(Material);
}

uint8 USOMaterialInteractionComponent::ComputeDismantleCollapseCount(const ASOMaterial* Material) const
{
	if (!IsValid(Material))
	{
		return 0;
	}
	const int32 Count = ASOMaterial::ComputeCollapse(GetWorld(), Material).Num();
	return static_cast<uint8>(FMath::Clamp(Count, 0, 255));
}

void USOMaterialInteractionComponent::CompleteDismantle()
{
	ASOMaterial* Material = DismantleMaterial.Get();
	const bool bValid = IsDismantleStillValid(Material);
	ClearDismantle();

	if (bValid)
	{
		Material->Dismantle();
	}
	else
	{
		Client_JoinRejected(EJoinRejectReason::Interrupted);
	}
}

void USOMaterialInteractionComponent::ClearDismantle()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DismantleCompleteTimer);
		World->GetTimerManager().ClearTimer(DismantleCheckTimer);
	}

	DismantleMaterial.Reset();
	DismantleProgress = FSOJoinProgress();
	bDismantleWillBreak = false;
	DismantleCollapseCount = 0;
}
#pragma endregion

void USOMaterialInteractionComponent::Client_JoinRejected_Implementation(EJoinRejectReason Reason)
{
	bLocalJoinRequested = false;
	OnJoinRejected.Broadcast(Reason);
}

void USOMaterialInteractionComponent::BeginJoin(
	ASOMaterial* Material, USOInventoryComponent* Inventory, int32 SlotIndex,
	UPrimitiveComponent* Surface, const FVector& AimPoint, const FVector& AimNormal)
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

	if(!IsValid(Material) || Material->GetJointCount() != 0 ||
		(Material->GetState() != EMaterialState::Free &&
			Material->GetState() != EMaterialState::Supported))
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

	if (EndIndex == INDEX_NONE || !IsValid(Surface) ||
		AimPoint.ContainsNaN() || AimNormal.ContainsNaN())
	{
		RejectJoin(EJoinRejectReason::NoSurface);
		return;
	}

	// 클라이언트가 조준한 지점과 서버가 다시 쏜 선의 허용 오차. 관대하게 둔다
	const double AimTolerance = JoinAimTolerance;
	const FVector ViewStart = Me->GetPawnViewLocation();
	const FVector Direction = (AimPoint - ViewStart).GetSafeNormal();

	FHitResult ServerFace;
	if (Direction.IsNearlyZero() ||
		FVector::DistSquared(ViewStart, AimPoint) >
		FMath::Square(static_cast<double>(MaxJoinDistance) + AimTolerance) ||
		FVector::DotProduct(Me->GetBaseAimRotation().Vector(), Direction) < 0.7071 ||
		!TraceGrabSurface(ViewStart, AimPoint + Direction * AimTolerance, ServerFace) ||
		ServerFace.GetComponent() != Surface ||
		FVector::DistSquared(ServerFace.ImpactPoint, AimPoint) >
		FMath::Square(AimTolerance) ||
		FVector::DotProduct(ServerFace.ImpactNormal, AimNormal.GetSafeNormal()) < JoinAimNormalDotMin ||
		!Material->IsStaticJointFaceInContact(
			EndIndex, Surface, ServerFace.ImpactPoint, ServerFace.ImpactNormal, 5.0))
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
	JoinSurface = Surface;
	JoinFacePoint = ServerFace.ImpactPoint;
	JoinFaceNormal = ServerFace.ImpactNormal;
	JoinStartTime = GetWorld()->GetTimeSeconds();

	const AGameStateBase* GameState = GetWorld()->GetGameState();
	JoinProgress.HoldTime = ItemData->JoinHoldTime;
	JoinProgress.StartServerTime = GameState ? GameState->GetServerWorldTimeSeconds() : JoinStartTime;

	GetWorld()->GetTimerManager().SetTimer(
		JoinContactTimer, this,
		&USOMaterialInteractionComponent::CheckActiveJoinContact,
		0.05f, true);

	// 게이지가 다 차면 키를 떼지 않아도 서버가 바로 접합을 완료한다.
	// 그 전에 키를 떼면 기존처럼 완료 요청 → TooEarly로 거절·정리된다.
	GetWorld()->GetTimerManager().SetTimer(
		JoinAutoCompleteTimer, this,
		&USOMaterialInteractionComponent::CompleteJoin,
		FMath::Max(JoinProgress.HoldTime, 0.01f), false);

	NotifyJoinProgressChanged();
}

void USOMaterialInteractionComponent::CompleteJoin()
{
	if (!GetOwner()->HasAuthority() || !JoinInventory.IsValid())
	{
		return;
	}

	if (GetWorld()->GetTimeSeconds() - JoinStartTime + JoinTimeTolerance <
		JoinProgress.HoldTime)
	{
		RejectJoin(EJoinRejectReason::TooEarly);
		ClearJoin();
		return;
	}

	USOInventoryComponent* Inventory = JoinInventory.Get();
	USOInventoryComponent* MyInventory = GetOwnerInventory();
	ASOMaterial* Material = JoinMaterial.Get();
	const APlayerState* MyState = GetOwnerPlayerState();

	const FInventorySlot* Slot = Inventory->GetSlot(JoinSlotIndex);
	const bool bSlotOk = MyState && Slot && Slot->LockType == EInventoryLockType::Work && Slot->LockOwner == MyState;

	if (!MyInventory || !MyInventory->CanAccessInventory(Inventory) ||
		!bSlotOk || !IsActiveJoinContactValid())
	{
		RejectJoin(EJoinRejectReason::Interrupted);
		ClearJoin();
		return;
	}

	const FName ItemID = Slot->ItemID;
	const FSOItemData* ItemData = Inventory->FindItemData(ItemID);
	const int32 SlotIndex = JoinSlotIndex;
	if (!ItemData || !Inventory->CanConsumeForJoint(SlotIndex))
	{
		RejectJoin(EJoinRejectReason::NotEnough);
		ClearJoin();
		return;
	}

	ACharacter* Supporter = Material->GetState() == EMaterialState::Supported ? Material->GetLeader() : nullptr;

	const bool bCommitted = Material->TryCommitStaticJoint(
		JoinEndIndex, ItemID, ItemData->JointMaxDurability, ItemData->bUnbreakable,
		JoinSurface.Get(), JoinFacePoint, JoinFaceNormal,
		[Inventory, SlotIndex]()
		{
			return Inventory->ConsumeForJoint(SlotIndex);
		},
		// E 길게 누르는 접합: 부서지지 않는 접합 아이템(못)이면 못, 아니면 본드로 기록
		ItemData->bUnbreakable ? ESOJointMethod::Nail : ESOJointMethod::Bond);

	if (!bCommitted)
	{
		RejectJoin(EJoinRejectReason::Interrupted);
		ClearJoin();
		return;
	}

	if (IsValid(Supporter))
	{
		USOMaterialInteractionComponent* SupportInteraction = Supporter->FindComponentByClass<USOMaterialInteractionComponent>();
		if (SupportInteraction && SupportInteraction->SupportedMaterial.Get() == Material)
		{
			SupportInteraction->EndSupport();
		}
	}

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
	GetWorld()->GetTimerManager().ClearTimer(JoinContactTimer);
	GetWorld()->GetTimerManager().ClearTimer(JoinAutoCompleteTimer);
	JoinSurface.Reset();
	JoinFacePoint = FVector::ZeroVector;
	JoinFaceNormal = FVector::ZeroVector;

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
	const ACharacter* Me = GetOwnerCharacter();

	const USceneComponent* Hand = Me ? Me->FindComponentByTag<USceneComponent>(TEXT("GrabPoint")) : nullptr;
	if (!Hand || MaxJoinDistance <= 0.f)
	{
		return nullptr;
	}

	ASOMaterial* Nearest = nullptr;

	double BestDistance = FMath::Square(static_cast<double>(MaxJoinDistance));

	for (TActorIterator<ASOMaterial> It(GetWorld()); It; ++It)
	{
		ASOMaterial* Material = *It;
		if (Material->GetJointCount() != 0 ||
			(Material->GetState() != EMaterialState::Free &&
				Material->GetState() != EMaterialState::Supported))
		{
			continue;
		}

		for (int32 EndIndex = 0; EndIndex < 2; ++EndIndex)
		{
			FVector End;
			if (Material->GetEndLocation(EndIndex, End))
			{
				const double Distance = FVector::DistSquared(
					Hand->GetComponentLocation(), End);
				if (Distance < BestDistance)
				{
					BestDistance = Distance;
					Nearest = Material;
				}
			}
		}
	}

	return Nearest;
}

int32 USOMaterialInteractionComponent::FindJoinEnd(ASOMaterial* Material) const
{
	const ACharacter* Me = GetOwnerCharacter();
	const USceneComponent* Hand = Me ? Me->FindComponentByTag<USceneComponent>(TEXT("GrabPoint")) : nullptr;
	if (!Hand || !IsValid(Material) || MaxJoinDistance <= 0.f)
	{
		return INDEX_NONE;
	}

	int32 BestEnd = INDEX_NONE;

	double BestDistance = FMath::Square(static_cast<double>(MaxJoinDistance));

	for (int32 EndIndex = 0; EndIndex < 2; ++EndIndex)
	{
		FVector End;
		if (Material->GetEndLocation(EndIndex, End))
		{
			const double Distance = FVector::DistSquared(
				Hand->GetComponentLocation(), End);
			if (Distance < BestDistance)
			{
				BestDistance = Distance;
				BestEnd = EndIndex;
			}
		}
	}

	return BestEnd;
}

bool USOMaterialInteractionComponent::IsActiveJoinContactValid() const
{
	const ACharacter* Me = GetOwnerCharacter();

	const USceneComponent* Hand = Me ? Me->FindComponentByTag<USceneComponent>(TEXT("GrabPoint")) : nullptr;
	ASOMaterial* Material = JoinMaterial.Get();

	FVector End;

	return Hand && IsValid(Material) && MaxJoinDistance > 0.f &&
		Material->GetJointCount() == 0 &&
		(Material->GetState() == EMaterialState::Free ||
			Material->GetState() == EMaterialState::Supported) &&
		Material->GetEndLocation(JoinEndIndex, End) &&
		FVector::DistSquared(Hand->GetComponentLocation(), End) <
		FMath::Square(static_cast<double>(MaxJoinDistance)) &&
		Material->IsStaticJointFaceInContact(
			JoinEndIndex, JoinSurface.Get(), JoinFacePoint, JoinFaceNormal, 7.0);
}

void USOMaterialInteractionComponent::CheckActiveJoinContact()
{
	if (!IsActiveJoinContactValid())
	{
		RejectJoin(EJoinRejectReason::Interrupted);
		ClearJoin();
	}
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

