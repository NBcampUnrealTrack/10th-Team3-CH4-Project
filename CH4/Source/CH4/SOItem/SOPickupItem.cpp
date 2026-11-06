// Fill out your copyright notice in the Description page of Project Settings.


#include "SOPickupItem.h"
#include "Components/StaticMeshComponent.h"
#include "Net/UnrealNetwork.h"

// Sets default values
ASOPickupItem::ASOPickupItem()
{
 	// Set this actor to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);

}

// Called when the game starts or when spawned
void ASOPickupItem::BeginPlay()
{
	Super::BeginPlay();
	
}

void ASOPickupItem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, ItemID);
	DOREPLIFETIME(ThisClass, Quantity);
	DOREPLIFETIME(ThisClass, RemainingAmount);
}

void ASOPickupItem::SetQuantity(int32 NewQuantity)
{
	if (!HasAuthority())
	{
		return;
	}

	Quantity = NewQuantity;
}

void ASOPickupItem::InitItem(FName NewItemID, int32 NewQuantity, int32 NewRemainingAmount)
{
	if (!HasAuthority())
	{
		return;
	}
	ItemID = NewItemID;
	Quantity = NewQuantity;
	RemainingAmount = NewRemainingAmount;
}


