#include "Level/SOMapBoundary.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameMode/SOGameMode.h"

void ASOMapBoundary::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);

	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (!HasAuthority() || !Pawn || !Pawn->GetPlayerState())
	{
		return;
	}

	if (ASOGameMode* GameMode = GetWorld()->GetAuthGameMode<ASOGameMode>())
	{
		GameMode->KillPlayer(Pawn->GetPlayerState(), GameMode->GetMatchId());
	}
}
