#include "Environment/SODrowningSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Environment/SOWaterRise.h"
#include "GameFramework/Character.h"
#include "GameMode/SOGameMode.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "HAL/IConsoleManager.h"
#include "SOLogChannels.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "WaterSubsystem.h"

namespace SODrowning
{
	TAutoConsoleVariable<float> CVarDepth(
		TEXT("so.Drown.Depth"), 0.f,
		TEXT("Extra depth (cm) below the capsule center before a player drowns. Negative = earlier."));

	TAutoConsoleVariable<float> CVarWaterOffset(
		TEXT("so.Drown.WaterOffset"), 0.f,
		TEXT("Cheat. Raise the water level used for drowning by this many cm (test: 100000)."),
		ECVF_Cheat);

	TAutoConsoleVariable<int32> CVarDebug(
		TEXT("so.Drown.Debug"), 0,
		TEXT("1 = draw the drowning water level around my character and print the ocean values (compare with the visible sea)."));
}

void USODrowningSubsystem::DrawDebug(float WaterZ) const
{
	// 판정 수면(파란 판)과 바다 액터가 받은 값을 화면에 띄워, 보이는 바다와 비교한다
	UWorld* World = GetWorld();
	const APlayerController* PC = World->GetFirstPlayerController();
	const APawn* Pawn = PC && PC->IsLocalController() ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}

	const FVector Center(Pawn->GetActorLocation().X, Pawn->GetActorLocation().Y, WaterZ);
	DrawDebugSolidBox(World, Center, FVector(1500.f, 1500.f, 2.f), FColor(40, 120, 255, 70));
	DrawDebugBox(World, Center, FVector(1500.f, 1500.f, 2.f), FColor(40, 120, 255), false, -1.f, 0, 4.f);

	if (GEngine)
	{
		const UWaterSubsystem* Water = UWaterSubsystem::GetWaterSubsystem(World);
		UWaterSubsystem* MutableWater = const_cast<UWaterSubsystem*>(Water);
		const bool bOcean = MutableWater && MutableWater->GetOceanBodyComponent().IsValid();
		const ASOGameState* State = World->GetGameState<ASOGameState>();
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(reinterpret_cast<UPTRINT>(this)), 0.f, FColor::Cyan, FString::Printf(
			TEXT("[Drown] time %.0fs | judge water Z %.0f | my waist Z %.0f | ocean comp %s base %.0f + flood %.0f = %.0f"),
			State ? State->GetMatchTime() : 0.f, WaterZ, Pawn->GetActorLocation().Z,
			bOcean ? TEXT("OK") : TEXT("MISSING"),
			Water ? Water->GetOceanBaseHeight() : 0.f,
			Water ? Water->GetOceanFloodHeight() : 0.f,
			Water ? Water->GetOceanTotalHeight() : 0.f));
	}
}

bool USODrowningSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	// 클라이언트에도 생기지만 GameMode 가 없어 아무것도 하지 않는다
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

TStatId USODrowningSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USODrowningSubsystem, STATGROUP_Tickables);
}

void USODrowningSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	UWorld* World = GetWorld();
	const ASOGameState* State = World ? World->GetGameState<ASOGameState>() : nullptr;
	ASOGameMode* GameMode = World ? World->GetAuthGameMode<ASOGameMode>() : nullptr;
	const bool bDebug = SODrowning::CVarDebug.GetValueOnGameThread() != 0;
	if (!State || (!GameMode && !bDebug) || State->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		return;
	}

	if (!WaterRise.IsValid())
	{
		if (World->GetTimeSeconds() < NextWaterSearchTime)
		{
			return;
		}
		NextWaterSearchTime = World->GetTimeSeconds() + 2.f;
		TActorIterator<ASOWaterRise> It(World);
		WaterRise = It ? *It : nullptr;
		if (!WaterRise.IsValid())
		{
			return;
		}
	}

	// 차오르는 바다 높이만 본다. 파도(잠깐 맵 전체 수면이 오르는 것)는 밀기만 하고 죽이지 않는다
	const float WaterZ = WaterRise->GetWaterZAtTime(State->GetMatchTime())
		+ SODrowning::CVarWaterOffset.GetValueOnGameThread();
	const float Depth = SODrowning::CVarDepth.GetValueOnGameThread();

	if (bDebug)
	{
		DrawDebug(WaterZ);
	}
	if (!GameMode)
	{
		return; // 판정은 서버만
	}

	for (APlayerState* Member : State->PlayerArray)
	{
		const ASOMatchPlayerState* MatchPlayer = Cast<ASOMatchPlayerState>(Member);
		const ACharacter* Character = Member ? Cast<ACharacter>(Member->GetPawn()) : nullptr;
		if (!Character || !MatchPlayer || MatchPlayer->IsDead())
		{
			continue;
		}

		// 허리(캡슐 가운데)가 잠기면 쓰러진다
		const float WaistZ = Character->GetActorLocation().Z;
		if (WaistZ + Depth < WaterZ)
		{
			UE_LOG(LogSOMatch, Log, TEXT("%s fell into the water (waist %.0f < water %.0f)"), *Member->GetPlayerName(), WaistZ, WaterZ);
			GameMode->KillPlayer(Member, State->GetMatchId());
		}
	}
}
