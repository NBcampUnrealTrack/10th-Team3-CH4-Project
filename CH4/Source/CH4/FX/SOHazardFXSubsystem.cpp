#include "FX/SOHazardFXSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "FX/SOHazardFX.h"
#include "../Environment/SOWaveDirector.h"
#include "../Environment/SOWindDirector.h"

bool USOHazardFXSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

void USOHazardFXSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 바람/파도가 있는 맵에서만
	if (!TActorIterator<ASOWindDirector>(&InWorld) && !TActorIterator<ASOWaveDirector>(&InWorld))
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	HazardFX = InWorld.SpawnActor<ASOHazardFX>(ASOHazardFX::StaticClass(), FTransform::Identity, Params);
}
