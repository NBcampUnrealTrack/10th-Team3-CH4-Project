#include "SOMaterial/SOPlankWaveSubsystem.h"

#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Environment/SOWaveDirector.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "SOMaterial/SOMaterial.h"
#include "TimerManager.h"

namespace
{
	FAutoConsoleCommandWithWorldAndArgs CmdTestWave(
		TEXT("so.Plank.TestWave"),
		TEXT("Server cheat. Hit planks with a wave now. Arg: crest height offset in cm above the first player's feet (default 250)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World || World->GetNetMode() == NM_Client)
			{
				return;
			}
			const float Offset = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 250.f;
			float FeetZ = 0.f;
			if (const APlayerController* PC = World->GetFirstPlayerController())
			{
				if (const ACharacter* Character = Cast<ACharacter>(PC->GetPawn()))
				{
					FeetZ = Character->GetActorLocation().Z - Character->GetSimpleCollisionHalfHeight();
				}
			}
			if (USOPlankWaveSubsystem* Subsystem = World->GetSubsystem<USOPlankWaveSubsystem>())
			{
				Subsystem->ApplyWaveNow(FeetZ + Offset);
			}
		}),
		ECVF_Cheat);
}

bool USOPlankWaveSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

void USOPlankWaveSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (InWorld.GetNetMode() == NM_Client)
	{
		return;
	}
	BindDirector();
}

void USOPlankWaveSubsystem::Deinitialize()
{
	if (ASOWaveDirector* Director = WaveDirector.Get())
	{
		Director->OnWaveHit.RemoveDynamic(this, &USOPlankWaveSubsystem::HandleWaveHit);
	}
	Super::Deinitialize();
}

void USOPlankWaveSubsystem::BindDirector()
{
	UWorld* World = GetWorld();
	if (!World || WaveDirector.IsValid())
	{
		return;
	}

	TActorIterator<ASOWaveDirector> It(World);
	if (It)
	{
		WaveDirector = *It;
		It->OnWaveHit.AddUniqueDynamic(this, &USOPlankWaveSubsystem::HandleWaveHit);
		World->GetTimerManager().ClearTimer(BindRetryTimer);
		return;
	}

	// 디렉터가 나중에 생기는 맵(스트리밍 등)을 위해 잠시 뒤 다시 찾는다
	World->GetTimerManager().SetTimer(BindRetryTimer, this, &USOPlankWaveSubsystem::BindDirector, 2.f, false);
}

void USOPlankWaveSubsystem::HandleWaveHit(int32 WaveIndex, float CrestZ)
{
	ApplyWaveNow(CrestZ);
}

void USOPlankWaveSubsystem::ApplyWaveNow(float CrestZ)
{
	const ASOWaveDirector* Director = WaveDirector.Get();
	const UBoxComponent* Area = Director ? Director->FindComponentByClass<UBoxComponent>() : nullptr;
	const FVector Direction = Director ? Director->GetActorForwardVector() : FVector::ForwardVector;
	ASOMaterial::ApplyWaveHit(GetWorld(), Area, Direction, CrestZ, Director ? Director->GetPlankPlayerRange() : 0.f);
}
