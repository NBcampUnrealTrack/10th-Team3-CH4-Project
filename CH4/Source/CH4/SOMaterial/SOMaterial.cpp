// Fill out your copyright notice in the Description page of Project Settings.


#include "SOMaterial.h"
#include "Net/UnrealNetwork.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Character.h"

// Sets default values
ASOMaterial::ASOMaterial()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("PhysicsActor"));

}

void ASOMaterial::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, State);
	DOREPLIFETIME(ThisClass, Leader);
	DOREPLIFETIME(ThisClass, Assistant);
}

void ASOMaterial::SetState(EMaterialState NewState, ACharacter* NewLeader)
{
	if (!HasAuthority())
	{
		return;
	}

	bool bNeedsLeader = (NewState == EMaterialState::Carried || NewState == EMaterialState::Supported );

	if (bNeedsLeader && !IsValid(NewLeader))
	{
		return;
	}

	State = NewState;
	Leader = bNeedsLeader ? NewLeader : nullptr;

	if (NewState != EMaterialState::Carried)
	{
		Assistant = nullptr;
	}

	ApplyState();
}

void ASOMaterial::BeginPlay()
{
	Super::BeginPlay();
	ApplyState();
}

void ASOMaterial::OnRep_State()
{
	ApplyState();
}

void ASOMaterial::OnRep_Leader()
{
	ApplyState();
}

void ASOMaterial::ApplyState()
{
	if (State == EMaterialState::Carried)
	{
		USceneComponent* GrabPoint = FindGrabPoint(Leader);

		if (!GrabPoint)
		{
			return;
		}

		MeshComponent->SetSimulatePhysics(false);
		MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		AttachToComponent(GrabPoint, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		return;
	}

	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	MeshComponent->SetSimulatePhysics(State == EMaterialState::Free);


}

USceneComponent* ASOMaterial::FindGrabPoint(ACharacter* Character) const
{
	if (!IsValid(Character))
	{
		return nullptr;
	}

	return Character->FindComponentByTag<USceneComponent>(TEXT("GrabPoint"));
}



