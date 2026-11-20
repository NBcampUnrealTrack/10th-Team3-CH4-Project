// Fill out your copyright notice in the Description page of Project Settings.


#include "SOBackpack.h"
#include "../SOInventory/SOInventoryComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Net/UnrealNetwork.h"

// Sets default values
ASOBackpack::ASOBackpack()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);

	InventoryComponent = CreateDefaultSubobject<USOInventoryComponent>(TEXT("InventoryComponent"));

	SetReplicateMovement(true);
}

void ASOBackpack::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ThisClass, bIsEquipped);
}

// Called when the game starts or when spawned
void ASOBackpack::BeginPlay()
{
	Super::BeginPlay();
}

void ASOBackpack::OnRep_IsEquipped()
{
	ApplyEquippedState(bIsEquipped);
}

void ASOBackpack::Equip(AActor* Wearer)
{
	if (!HasAuthority() || !IsValid(Wearer))
	{
		return;
	}

	bIsEquipped = true;
	
	AttachToActor(Wearer, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	SetActorRelativeTransform(EquipOffset);
	
	ApplyEquippedState(bIsEquipped);
}

void ASOBackpack::ApplyEquippedState(bool bNewIsEquipped)
{
	if (bNewIsEquipped)
	{
		MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	else
	{
		MeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
}


