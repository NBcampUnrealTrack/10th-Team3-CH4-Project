#include "FX/SOGameSoundSubsystem.h"

#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/SOGameState.h"
#include "GameMode/SOMatchPlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Player/Component/SOBondGunComponent.h"
#include "Player/Component/SOHoldingPipeComponent.h"
#include "Player/Component/SONailGunComponent.h"
#include "SOMaterial/SOMaterial.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace SOGameSound
{
	TAutoConsoleVariable<float> CVarVolume(
		TEXT("so.Sound.Volume"), 1.f,
		TEXT("Overall volume of Stick On gameplay sounds."));

	TAutoConsoleVariable<float> CVarMusic(
		TEXT("so.Sound.Music"), 1.f,
		TEXT("Background music volume (0 = off)."));

	constexpr float HearRange = 4500.f;      // 이보다 먼 캐릭터·판자 소리는 안 낸다
	constexpr float MaterialScanInterval = 0.1f;
	constexpr float MusicVolume = 0.35f;
	constexpr float MusicFadeTime = 1.5f;

	USoundBase* Load(const TCHAR* Name)
	{
		// 한 번 찾은 결과(없음 포함)를 기억한다. 없는 에셋을 매번 찾지 않게
		static TMap<FString, TWeakObjectPtr<USoundBase>> Cache;
		static TSet<FString> Missing;
		const FString Key(Name);
		if (const TWeakObjectPtr<USoundBase>* Found = Cache.Find(Key); Found && Found->IsValid())
		{
			return Found->Get();
		}
		if (Missing.Contains(Key))
		{
			return nullptr;
		}
		const FString Path = FString::Printf(TEXT("/Game/Stick_On/Audio/Game/%s.%s"), Name, Name);
		USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Sound)
		{
			Cache.Add(Key, Sound);
		}
		else
		{
			Missing.Add(Key);
		}
		return Sound;
	}

	// <이름> 이 없으면 <이름>_0, _1 ... 중 하나를 무작위로 (발소리처럼 여러 벌인 소리)
	USoundBase* LoadRandom(const TCHAR* Name)
	{
		if (USoundBase* Single = Load(Name))
		{
			return Single;
		}
		TArray<USoundBase*, TInlineAllocator<8>> Variants;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			if (USoundBase* Variant = Load(*FString::Printf(TEXT("%s_%d"), Name, Index)))
			{
				Variants.Add(Variant);
			}
		}
		return Variants.Num() > 0 ? Variants[FMath::RandRange(0, Variants.Num() - 1)] : nullptr;
	}
}

bool USOGameSoundSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer && Super::ShouldCreateSubsystem(Outer);
}

void USOGameSoundSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// 3D 소리: 가까이선 또렷하고 멀어질수록 작아진다
	WorldAttenuation = NewObject<USoundAttenuation>(this, TEXT("SOWorldAttenuation"));
	FSoundAttenuationSettings& Settings = WorldAttenuation->Attenuation;
	Settings.bAttenuate = true;
	Settings.bSpatialize = true;
	Settings.AttenuationShape = EAttenuationShape::Sphere;
	Settings.AttenuationShapeExtents = FVector(300.f, 0.f, 0.f);
	Settings.FalloffDistance = SOGameSound::HearRange - 300.f;
	Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;

	bMenuWorld = InWorld.GetMapName().Contains(TEXT("L_MainMenu"));
}

void USOGameSoundSubsystem::Deinitialize()
{
	for (TPair<TWeakObjectPtr<ACharacter>, FCharacterTrack>& Pair : Characters)
	{
		if (UAudioComponent* Loop = Pair.Value.SprayLoop.Get())
		{
			Loop->Stop();
		}
	}
	Characters.Reset();
	if (MusicComponent)
	{
		MusicComponent->Stop();
		MusicComponent = nullptr;
	}
	Super::Deinitialize();
}

TStatId USOGameSoundSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USOGameSoundSubsystem, STATGROUP_Tickables);
}

void USOGameSoundSubsystem::PlayAt(const TCHAR* Name, const FVector& Location, float Volume, float PitchJitter)
{
	USoundBase* Sound = SOGameSound::LoadRandom(Name);
	UWorld* World = GetWorld();
	if (!Sound || !World)
	{
		return;
	}
	const float Pitch = 1.f + FMath::FRandRange(-PitchJitter, PitchJitter);
	UGameplayStatics::PlaySoundAtLocation(World, Sound, Location, Volume * SOGameSound::CVarVolume.GetValueOnGameThread(),
		Pitch, 0.f, WorldAttenuation);
}

void USOGameSoundSubsystem::PlayUISound(const TCHAR* Name, float Volume)
{
	if (USoundBase* Sound = SOGameSound::Load(Name))
	{
		UGameplayStatics::PlaySound2D(GetWorld(), Sound, Volume * SOGameSound::CVarVolume.GetValueOnGameThread());
	}
}

void USOGameSoundSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay())
	{
		return;
	}

	const APlayerController* LocalPC = World->GetFirstPlayerController();
	FVector Listener = FVector::ZeroVector;
	if (LocalPC && LocalPC->PlayerCameraManager)
	{
		Listener = LocalPC->PlayerCameraManager->GetCameraLocation();
	}

	// 사라진 캐릭터 정리
	for (auto It = Characters.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid())
		{
			if (UAudioComponent* Loop = It->Value.SprayLoop.Get())
			{
				Loop->Stop();
			}
			It.RemoveCurrent();
		}
	}

	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* Character = *It;
		if (!Character->GetPlayerState() || FVector::DistSquared(Character->GetActorLocation(), Listener) > FMath::Square(SOGameSound::HearRange))
		{
			continue;
		}
		const bool bNew = !Characters.Contains(Character);
		FCharacterTrack& Track = Characters.FindOrAdd(Character);
		if (bNew)
		{
			// 처음 보는 순간의 상태를 기준으로 삼아 그때 소리가 나지 않게
			Track.LastLocation = Character->GetActorLocation();
			Track.bFalling = Character->GetCharacterMovement() && Character->GetCharacterMovement()->IsFalling();
			const ASOMatchPlayerState* MatchState = Character->GetPlayerState<ASOMatchPlayerState>();
			Track.bDead = MatchState && MatchState->IsDead();
			if (const USONailGunComponent* Nail = Character->FindComponentByClass<USONailGunComponent>())
			{
				Track.NailMagazine = Nail->GetMagazine();
				Track.bNailEquipped = Nail->IsEquipped();
			}
			if (const USOBondGunComponent* Bond = Character->FindComponentByClass<USOBondGunComponent>())
			{
				Track.bBondEquipped = Bond->IsEquipped();
			}
			continue;
		}
		UpdateCharacter(Character, Track, DeltaTime);
	}

	MaterialScanTimer -= DeltaTime;
	if (MaterialScanTimer <= 0.f)
	{
		MaterialScanTimer = SOGameSound::MaterialScanInterval;
		UpdateMaterials();
	}

	UpdateMatch();
	UpdateMusic(DeltaTime);
}

void USOGameSoundSubsystem::UpdateCharacter(ACharacter* Character, FCharacterTrack& Track, float DeltaTime)
{
	const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	if (!Move)
	{
		return;
	}

	const bool bLocal = Character->IsLocallyControlled();
	const float SelfScale = bLocal ? 0.7f : 1.f; // 내 발소리는 조금 작게
	const FVector Location = Character->GetActorLocation();
	const FVector Feet = Location - FVector(0.f, 0.f, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const FVector Delta = Location - Track.LastLocation;
	Track.LastLocation = Location;

	// 쓰러짐: 첨벙 + 짧은 신음
	const ASOMatchPlayerState* MatchState = Character->GetPlayerState<ASOMatchPlayerState>();
	const bool bDead = MatchState && MatchState->IsDead();
	if (bDead && !Track.bDead)
	{
		PlayAt(TEXT("SW_SOSplash"), Feet, 1.f);
		PlayAt(TEXT("SW_SOFallGrunt"), Location, 0.9f, 0.04f);
	}
	Track.bDead = bDead;
	if (bDead)
	{
		if (UAudioComponent* Loop = Track.SprayLoop.Get())
		{
			Loop->Stop();
		}
		return;
	}

	// 점프·착지
	const bool bFalling = Move->IsFalling();
	if (bFalling && !Track.bFalling && Move->Velocity.Z > 150.f)
	{
		PlayAt(TEXT("SW_SOJump"), Feet, 0.85f * SelfScale);
	}
	if (!bFalling && Track.bFalling && Move->IsMovingOnGround() && Track.LastVelocityZ < -250.f)
	{
		const float Impact = FMath::GetMappedRangeValueClamped(FVector2f(250.f, 1200.f), FVector2f(0.45f, 1.f), -Track.LastVelocityZ);
		PlayAt(TEXT("SW_SOLand"), Feet, Impact * SelfScale);
		Track.StrideDistance = 0.f;
	}
	Track.bFalling = bFalling;
	Track.LastVelocityZ = Move->Velocity.Z;

	// 발소리: 걸은 거리마다 한 번. 빠를수록 보폭이 넓고 소리가 크다
	if (Move->IsMovingOnGround())
	{
		const float Speed = Move->Velocity.Size2D();
		if (Speed > 60.f)
		{
			Track.StrideDistance += Delta.Size2D();
			const float Stride = Speed > 450.f ? 150.f : 110.f;
			if (Track.StrideDistance >= Stride)
			{
				Track.StrideDistance = 0.f;
				const float Volume = FMath::GetMappedRangeValueClamped(FVector2f(60.f, 600.f), FVector2f(0.25f, 0.6f), Speed);
				PlayAt(TEXT("SW_SOFootstep"), Feet, Volume * SelfScale, 0.1f);
			}
		}
		else
		{
			Track.StrideDistance = 0.f;
		}
	}

	// 파이프 등반: 손을 옮길 때마다 쇳소리
	USOHoldingPipeComponent* Pipe = Character->FindComponentByClass<USOHoldingPipeComponent>(); // GetbHasPipe 가 const 가 아니다
	const bool bClimbing = Pipe && Pipe->GetbHasPipe();
	if (bClimbing && !Track.bClimbing)
	{
		PlayAt(TEXT("SW_SOClimbGrab"), Location, 0.7f * SelfScale);
		Track.ClimbDistance = 0.f;
	}
	if (bClimbing)
	{
		Track.ClimbDistance += FMath::Abs(Delta.Z);
		if (Track.ClimbDistance >= 60.f)
		{
			Track.ClimbDistance = 0.f;
			PlayAt(TEXT("SW_SOClimbGrab"), Location, 0.45f * SelfScale, 0.12f);
		}
	}
	Track.bClimbing = bClimbing;

	// 네일건: 꺼내기, 탄창이 줄면 발사
	if (const USONailGunComponent* Nail = Character->FindComponentByClass<USONailGunComponent>())
	{
		if (Nail->IsEquipped() && !Track.bNailEquipped)
		{
			PlayAt(TEXT("SW_SOToolEquip"), Location, 0.55f * SelfScale);
		}
		Track.bNailEquipped = Nail->IsEquipped();
		const int32 Magazine = Nail->GetMagazine();
		if (Track.NailMagazine >= 0 && Magazine < Track.NailMagazine)
		{
			PlayAt(TEXT("SW_SONailShot"), Location, 0.9f, 0.05f);
		}
		else if (Track.NailMagazine >= 0 && Magazine > Track.NailMagazine)
		{
			PlayAt(TEXT("SW_SOToolReload"), Location, 0.6f * SelfScale);
		}
		Track.NailMagazine = Magazine;
	}

	// 본드건: 꺼내기, 분사하는 동안 반복음
	if (const USOBondGunComponent* Bond = Character->FindComponentByClass<USOBondGunComponent>())
	{
		if (Bond->IsEquipped() && !Track.bBondEquipped)
		{
			PlayAt(TEXT("SW_SOToolEquip"), Location, 0.55f * SelfScale);
		}
		Track.bBondEquipped = Bond->IsEquipped();

		UAudioComponent* Loop = Track.SprayLoop.Get();
		if (Bond->IsSpraying() && !Loop)
		{
			if (USoundBase* Sound = SOGameSound::Load(TEXT("SW_SOBondSprayLoop")))
			{
				Loop = UGameplayStatics::SpawnSoundAttached(Sound, Character->GetRootComponent(), NAME_None, FVector::ZeroVector,
					EAttachLocation::KeepRelativeOffset, true, 0.55f * SOGameSound::CVarVolume.GetValueOnGameThread(),
					1.f, 0.f, WorldAttenuation);
				if (Loop)
				{
					Loop->FadeIn(0.1f, Loop->VolumeMultiplier);
				}
				Track.SprayLoop = Loop;
			}
		}
		else if (!Bond->IsSpraying() && Loop)
		{
			Loop->FadeOut(0.15f, 0.f);
			Track.SprayLoop = nullptr;
		}
	}
}

void USOGameSoundSubsystem::UpdateMaterials()
{
	UWorld* World = GetWorld();
	const APlayerController* LocalPC = World->GetFirstPlayerController();
	const FVector Listener = LocalPC && LocalPC->PlayerCameraManager ? LocalPC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;

	for (auto It = MaterialStates.CreateIterator(); It; ++It)
	{
		if (!It->Key.IsValid())
		{
			It.RemoveCurrent();
		}
	}

	for (TActorIterator<ASOMaterial> It(World); It; ++It)
	{
		ASOMaterial* Material = *It;
		const EMaterialState State = Material->GetState();
		EMaterialState* Previous = MaterialStates.Find(Material);
		if (!Previous)
		{
			MaterialStates.Add(Material, State);
			continue; // 처음 보면 기준만 잡는다
		}
		if (*Previous == State)
		{
			continue;
		}
		const EMaterialState From = *Previous;
		*Previous = State;

		if (!bMaterialBaselineTaken || FVector::DistSquared(Material->GetActorLocation(), Listener) > FMath::Square(SOGameSound::HearRange))
		{
			continue;
		}
		const FVector At = Material->GetActorLocation();
		if (State == EMaterialState::Joined)
		{
			PlayAt(TEXT("SW_SOPlankJoin"), At, 0.9f);
		}
		else if (State == EMaterialState::Carried && From != EMaterialState::Supported)
		{
			PlayAt(TEXT("SW_SOPlankPickup"), At, 0.6f);
		}
		else if (State == EMaterialState::Free && From != EMaterialState::Joined)
		{
			PlayAt(TEXT("SW_SOPlankDrop"), At, 0.7f);
		}
		else if (State == EMaterialState::Free && From == EMaterialState::Joined)
		{
			PlayAt(TEXT("SW_SOPlankDismantle"), At, 0.8f);
		}
	}
	bMaterialBaselineTaken = true;
}

void USOGameSoundSubsystem::UpdateMatch()
{
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	const ESOMatchPhase Phase = State ? State->GetMatchPhase() : ESOMatchPhase::None;
	if (Phase == LastPhase)
	{
		return;
	}
	const ESOMatchPhase From = LastPhase;
	LastPhase = Phase;
	if (From == ESOMatchPhase::None)
	{
		return; // 중간에 들어온 사람은 알림음 없이
	}

	switch (Phase)
	{
	case ESOMatchPhase::InProgress:
		PlayUISound(TEXT("SW_SOMatchStart"), 0.8f);
		break;
	case ESOMatchPhase::FailResult:
		PlayUISound(TEXT("SW_SOMatchFail"), 0.8f);
		break;
	case ESOMatchPhase::ClearResult:
		PlayUISound(TEXT("SW_SOMatchClear"), 0.8f);
		break;
	default:
		break;
	}
}

void USOGameSoundSubsystem::UpdateMusic(float DeltaTime)
{
	// 메뉴 = 메뉴 곡, 경기 중 = 경기 곡, 그 외(대기·시네마틱·결과) = 끔
	const ASOGameState* State = GetWorld()->GetGameState<ASOGameState>();
	FName Wanted = NAME_None;
	if (bMenuWorld)
	{
		Wanted = TEXT("SW_SOMusicMenu");
	}
	else if (State && State->GetMatchPhase() == ESOMatchPhase::InProgress)
	{
		Wanted = TEXT("SW_SOMusicMatch");
	}

	const float MusicScale = SOGameSound::CVarMusic.GetValueOnGameThread();
	if (MusicScale <= 0.f)
	{
		Wanted = NAME_None;
	}

	if (Wanted == PlayingMusic)
	{
		if (MusicComponent)
		{
			MusicComponent->SetVolumeMultiplier(SOGameSound::MusicVolume * MusicScale);
		}
		return;
	}

	if (MusicComponent)
	{
		MusicComponent->FadeOut(SOGameSound::MusicFadeTime, 0.f);
		MusicComponent = nullptr;
	}
	PlayingMusic = Wanted;
	if (Wanted.IsNone())
	{
		return;
	}
	if (USoundBase* Sound = SOGameSound::Load(*Wanted.ToString()))
	{
		MusicComponent = UGameplayStatics::CreateSound2D(GetWorld(), Sound, SOGameSound::MusicVolume * MusicScale, 1.f, 0.f, nullptr, false, false);
		if (MusicComponent)
		{
			MusicComponent->bIsUISound = true; // 일시정지 중에도 흐른다
			MusicComponent->FadeIn(SOGameSound::MusicFadeTime, SOGameSound::MusicVolume * MusicScale);
		}
	}
}
