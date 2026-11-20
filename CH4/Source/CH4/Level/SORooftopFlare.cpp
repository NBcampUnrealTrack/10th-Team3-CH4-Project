#include "Level/SORooftopFlare.h"

#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameMode/SOGameMode.h"
#include "SOLogChannels.h"

ASORooftopFlare::ASORooftopFlare()
{
	PrimaryActorTick.bCanEverTick = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);

	InteractionRange = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionRange"));
	InteractionRange->SetupAttachment(Mesh);
	// 메시 스케일 바꿔도 반경 유지
	InteractionRange->SetUsingAbsoluteScale(true);
	InteractionRange->SetSphereRadius(200.f);
	InteractionRange->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionRange->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionRange->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionRange->SetGenerateOverlapEvents(true);
}

void ASORooftopFlare::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);

	APawn* Pawn = Cast<APawn>(OtherActor);
	const ASOGameMode* GameMode = HasAuthority() ? GetWorld()->GetAuthGameMode<ASOGameMode>() : nullptr;
	if (Pawn && Pawn->GetPlayerState() && GameMode)
	{
		TryActivate(Pawn, GameMode->GetMatchId());
	}
}

bool ASORooftopFlare::TryActivate(APawn* Activator, int32 MatchId)
{
	if (!IsInRange(Activator))
	{
		UE_LOG(LogSOLevel, Log, TEXT("TryActivate ignored: %s out of range"), *GetNameSafe(Activator));
		return false;
	}

	ASOGameMode* GameMode = GetWorld()->GetAuthGameMode<ASOGameMode>();
	return GameMode && GameMode->TryClearMatch(Activator, MatchId);
}

bool ASORooftopFlare::IsInRange(const APawn* Pawn) const
{
	if (!Pawn)
	{
		return false;
	}

	const float Distance = FVector::Dist(Pawn->GetActorLocation(), InteractionRange->GetComponentLocation());
	return Distance <= InteractionRange->GetScaledSphereRadius() + Pawn->GetSimpleCollisionRadius();
}
