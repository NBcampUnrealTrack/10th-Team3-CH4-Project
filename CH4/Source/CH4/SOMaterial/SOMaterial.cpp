// Fill out your copyright notice in the Description page of Project Settings.


#include "SOMaterial.h"
#include "Net/UnrealNetwork.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Character.h"
#include "CoreGlobals.h"
#include "Engine/ReplicatedState.h"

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
	LogDropDiag(TEXT("OnRep_State"));
	ApplyState();
}

void ASOMaterial::OnRep_Leader()
{
	LogDropDiag(TEXT("OnRep_Leader"));
	ApplyState();
}

void ASOMaterial::ApplyState()
{
	LogDropDiag(TEXT("ApplyState.Begin"));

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

		if (MeshComponent->GetAttachParent() == GrabPoint)
		{
			bDropDiagArmed = true;
			LogDropDiag(TEXT("Carried.Applied"));
		}
		return;
	}

	if (State == EMaterialState::Free)
	{
		LogDropDiag(TEXT("Free.BeforeDetach"));
	}

	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	LogDropDiag(TEXT("ApplyState.AfterDetach"));

	MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	MeshComponent->SetSimulatePhysics(State == EMaterialState::Free);
	LogDropDiag(TEXT("ApplyState.End"));

}

USceneComponent* ASOMaterial::FindGrabPoint(ACharacter* Character) const
{
	if (!IsValid(Character))
	{
		return nullptr;
	}

	return Character->FindComponentByTag<USceneComponent>(TEXT("GrabPoint"));
}

void ASOMaterial::LogDropDiag(const TCHAR* Event, const FString& Detail) const
{
	if (!bDropDiagArmed)
	{
		return;
	}

	UE_LOG(
		LogTemp,
		Log,
		TEXT("[DropDiag] %s %s %s frame=%llu state=%d attached=%d sim=%d pos=%s %s"),
		GetNetMode() == NM_Client ? TEXT("Client") : TEXT("Server"),
		*GetName(),
		Event,
		static_cast<unsigned long long>(GFrameCounter),
		static_cast<int32>(State),
		MeshComponent->GetAttachParent() != nullptr,
		MeshComponent->IsSimulatingPhysics(),
		*MeshComponent->GetComponentLocation().ToCompactString(),
		*Detail);
}

void ASOMaterial::OnRep_ReplicatedMovement()
{
	if (bDropDiagArmed)
	{
		const FRepMovement& Movement = GetReplicatedMovement();

		LogDropDiag(
			TEXT("MoveRep.BeforeSuper"),
			FString::Printf(
				TEXT("repPhysics=%d target=%s"),
				static_cast<int32>(Movement.bRepPhysics),
				*Movement.Location.ToCompactString()));
	}

	Super::OnRep_ReplicatedMovement();
	LogDropDiag(TEXT("MoveRep.AfterSuper"));
}

void ASOMaterial::OnRep_AttachmentReplication()
{
	LogDropDiag(TEXT("AttachRep.BeforeSuper"));
	Super::OnRep_AttachmentReplication();
	LogDropDiag(TEXT("AttachRep.AfterSuper"));
}

