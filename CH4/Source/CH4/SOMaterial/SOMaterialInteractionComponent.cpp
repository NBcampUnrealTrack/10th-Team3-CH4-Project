// Fill out your copyright notice in the Description page of Project Settings.


#include "SOMaterialInteractionComponent.h"
#include "SOMAterial.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"
#include "EngineUtils.h"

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
}

void USOMaterialInteractionComponent::RequestGrab()
{
	ACharacter* Me = GetOwnerCharacter();

	if (!Me || CarriedMaterial)
	{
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
	ReleaseCarried();
}

void USOMaterialInteractionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ReleaseCarried();
	}

	Super::EndPlay(EndPlayReason);
}

void USOMaterialInteractionComponent::Server_Grab_Implementation(ASOMaterial* Material)
{
	TryGrab(Material);
}

void USOMaterialInteractionComponent::Server_Release_Implementation()
{
	ReleaseCarried();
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

	if (Material->GetState() != EMaterialState::Carried)
	{
		return;
	}

	CarriedMaterial = Material;
}

void USOMaterialInteractionComponent::ReleaseCarried()
{
	if (!GetOwner()->HasAuthority())
	{
		return;
	}

	ASOMaterial* Material = CarriedMaterial;
	CarriedMaterial = nullptr;

	if (!IsValid(Material))
	{
		return;
	}

	if (Material->GetState() == EMaterialState::Carried && Material->GetLeader() == GetOwnerCharacter())
	{
		Material->SetState(EMaterialState::Free, nullptr);
	}
}

ACharacter* USOMaterialInteractionComponent::GetOwnerCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}
