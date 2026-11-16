// SOExtendHandComponent.cpp


#include "Player/Component/SOExtendHandComponent.h"

//#include "Player/Character/SOPlayerCharacter.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"
#include "DrawDebugHelpers.h"

USOExtendHandComponent::USOExtendHandComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	SetIsReplicatedByDefault(true);
}


void USOExtendHandComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerActor = Cast<ACharacter>(GetOwner());
}

void USOExtendHandComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USOExtendHandComponent, bIsGrabbing);
}

void USOExtendHandComponent::TryPlayerGrab() 
{
	if (!bIsGrabbing)
	{
		return;
	}
	APlayerController* PC = Cast<APlayerController>(OwnerActor->GetController());
	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);

	const FVector Start = ViewLoc;
	const FVector End = Start + ViewRot.Vector() * 300.0f;

	FHitResult HitResult;
	FCollisionQueryParams Params;

	Params.AddIgnoredActor(OwnerActor);
	const bool bHit = GetWorld()->LineTraceSingleByChannel(HitResult, Start, End, ECC_Pawn, Params);

	DrawDebugLine(GetWorld(), Start, End, bHit ? FColor::Blue : FColor::Red, false, 1.f, 0, 2.f);

	if (!bHit)
	{
		return;
	}
	ACharacter* OtherPlayer = Cast<ACharacter>(HitResult.GetActor());
	if (!IsValid(OtherPlayer))
	{
		return;
	}
	CravingPlayer(OtherPlayer);
	if (!OwnerActor->HasAuthority())
	{
		Server_CravingPlayer(OtherPlayer);
	}

}

void USOExtendHandComponent::SetbIsGrabbing(bool Temp)
{
	bIsGrabbing = Temp;

	if (!OwnerActor->HasAuthority())
	{
		Server_SetbIsGrabbing(Temp);
	}
}

void USOExtendHandComponent::CravingPlayer(ACharacter* OtherActor)
{
	FVector Dir = OwnerActor->GetActorLocation() - OtherActor->GetActorLocation();
	//Dir.Z = 0.0f;
	Dir = Dir.GetSafeNormal();

	const float PullStrength = 500.0f;
	const float UpForce = 300.0f;

	OtherActor->LaunchCharacter(Dir * PullStrength + FVector(0, 0, UpForce), true, true);

	bIsGrabbing = false;
}

void USOExtendHandComponent::Server_SetbIsGrabbing_Implementation(bool Temp)
{
	bIsGrabbing = Temp;
}

void USOExtendHandComponent::Server_CravingPlayer_Implementation(ACharacter* OtherActor)
{
	CravingPlayer(OtherActor);
}


