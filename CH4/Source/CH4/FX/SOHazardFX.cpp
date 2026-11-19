#include "FX/SOHazardFX.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FX/SOHazardCameraModifier.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "WaterSubsystem.h"
#include "Sound/SoundBase.h"
#include "../Environment/SOWaterRise.h"
#include "../Environment/SOWaveDirector.h"
#include "../Environment/SOWindDirector.h"
#include "../GameMode/SOGameState.h"
#include "../GameMode/SOMatchState.h"

CSV_DEFINE_CATEGORY(SOHazardFX, true);

namespace
{
	TAutoConsoleVariable<int32> CVarPreviewHazard(
		TEXT("so.FX.PreviewHazard"), 0,
		TEXT("Preview hazard FX once on this screen. 1 = gust (2s warning, 3s gust), 2 = wave (5s warning, then hit above your feet)."),
		ECVF_Cheat);

	TAutoConsoleVariable<float> CVarForceWind(
		TEXT("so.FX.ForceWind"), 0.f,
		TEXT("Use this wind scale even outside a match (0 = off). Streaks only show during a gust (use with so.FX.PreviewHazard 1 or so.FX.HoldGust 1)."),
		ECVF_Cheat);

	TAutoConsoleVariable<int32> CVarEnable(
		TEXT("so.FX.Enable"), 1,
		TEXT("Wind/gust/wave screen FX on this screen. 0 = off (for frame time comparison), 1 = on."),
		ECVF_Default);

	// 측정용: 수정 전처럼 조각을 옮긴 메시마다 매 프레임 렌더 프록시를 다시 만든다
	TAutoConsoleVariable<int32> CVarLegacyRenderDirty(
		TEXT("so.FX.LegacyRenderDirty"), 0,
		TEXT("Benchmark only. 1 = rebuild render state of every moved FX mesh each frame (old behaviour)."),
		ECVF_Cheat);

	// 측정용: 돌풍이 부는 상태를 계속 유지한다 (조각이 가장 많은 상황)
	TAutoConsoleVariable<int32> CVarHoldGust(
		TEXT("so.FX.HoldGust"), 0,
		TEXT("Benchmark only. 1 = keep the gust blowing on this screen."),
		ECVF_Cheat);

	// 측정용: N 프레임마다 0 연출 없음 → 1 수정 전 방식 → 2 수정 후 방식을 돌아가며 켠다.
	// 엔진의 -csvABTest 는 게임 모듈보다 먼저 콘솔 변수를 찾아서 so.FX.* 를 못 쓰므로 여기서 직접 바꾼다.
	TAutoConsoleVariable<int32> CVarBenchCycle(
		TEXT("so.FX.BenchCycle"), 0,
		TEXT("Benchmark only. >0 = every N frames cycle 0 FX off / 1 old render-dirty path / 2 new path, recorded as CSV stat SOHazardFX/BenchMode."),
		ECVF_Cheat);

	int32 GBenchMode = -1;

	// 측정용: 파도 때 수면이 오르내리며 SetOceanFloodHeight 가 불리는 비용을 잰다.
	// >0 = N 프레임마다 0 수면 고정 / 1 매 프레임 변경(파도 중 상황) / 2 0.25초마다 변경을 돌아가며, CSV 열 SOHazardFX/BenchFlood
	TAutoConsoleVariable<int32> CVarBenchFlood(
		TEXT("so.FX.BenchFlood"), 0,
		TEXT("Benchmark only. >0 = every N frames cycle 0 static water / 1 flood height change every frame / 2 change every 0.25s."),
		ECVF_Cheat);

	bool IsLegacyRenderDirty()
	{
		return GBenchMode >= 0 ? GBenchMode == 1 : CVarLegacyRenderDirty.GetValueOnGameThread() != 0;
	}

	constexpr int32 RibbonPool = 28;
	constexpr int32 DustPool = 50;
	constexpr int32 PaperPool = 20;
	constexpr int32 SprayPool = 48;
	constexpr int32 CrestCount = 7;
	constexpr float CrestWidth = 2000.f;
	constexpr float RibbonLength = 600.f;
	const FVector Parked(0.f, 0.f, -100000.f);

	const TCHAR* FXDir = TEXT("/Game/Stick_On/FX/Hazard/");
	const TCHAR* AudioDir = TEXT("/Game/Stick_On/Audio/Hazard/");

	template <typename T>
	T* LoadNamed(const TCHAR* Dir, const TCHAR* Name)
	{
		return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s%s.%s"), Dir, Name, Name));
	}
}

ASOHazardFX::ASOHazardFX()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bReplicates = false;
	SetActorEnableCollision(false);

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	auto MakeMesh = [this, Root](const TCHAR* Name, int32 CustomFloats)
	{
		UInstancedStaticMeshComponent* Mesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		Mesh->SetupAttachment(Root);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCastShadow(false);
		Mesh->bAffectDistanceFieldLighting = false;
		Mesh->NumCustomDataFloats = CustomFloats;
		return Mesh;
	};
	RibbonMeshes = { MakeMesh(TEXT("Ribbon0"), 7), MakeMesh(TEXT("Ribbon1"), 7), MakeMesh(TEXT("Ribbon2"), 7) };
	DustMesh = MakeMesh(TEXT("Dust"), 0);
	PaperMesh = MakeMesh(TEXT("Paper"), 0);
	CrestMesh = MakeMesh(TEXT("Crest"), 0);
	SprayMesh = MakeMesh(TEXT("Spray"), 0);

	auto MakeAudio = [this, Root](const TCHAR* Name)
	{
		UAudioComponent* Audio = CreateDefaultSubobject<UAudioComponent>(Name);
		Audio->SetupAttachment(Root);
		Audio->bAutoActivate = false;
		Audio->bAllowSpatialization = false;
		return Audio;
	};
	WindAudio = MakeAudio(TEXT("WindAudio"));
	GustRiseAudio = MakeAudio(TEXT("GustRiseAudio"));
	GustBlowAudio = MakeAudio(TEXT("GustBlowAudio"));
	WaveApproachAudio = MakeAudio(TEXT("WaveApproachAudio"));
	WaveCrashAudio = MakeAudio(TEXT("WaveCrashAudio"));
}

void ASOHazardFX::BeginPlay()
{
	Super::BeginPlay();

	UMaterialInterface* RibbonBase = LoadNamed<UMaterialInterface>(FXDir, TEXT("M_SOWindRibbon"));
	RibbonMaterial = RibbonBase ? UMaterialInstanceDynamic::Create(RibbonBase, this) : nullptr;

	const TCHAR* RibbonNames[] = { TEXT("SM_SOWindRibbon_0"), TEXT("SM_SOWindRibbon_1"), TEXT("SM_SOWindRibbon_2") };
	const float Hidden[7] = { 0.f, 1.f, 1.f, 0.f, 0.f, 0.f, 0.f };
	for (int32 MeshIndex = 0; MeshIndex < RibbonMeshes.Num(); ++MeshIndex)
	{
		UInstancedStaticMeshComponent* Mesh = RibbonMeshes[MeshIndex];
		Mesh->SetStaticMesh(LoadNamed<UStaticMesh>(FXDir, RibbonNames[MeshIndex]));
		if (RibbonMaterial)
		{
			Mesh->SetMaterial(0, RibbonMaterial);
		}
		for (int32 Index = 0; Index < RibbonPool; ++Index)
		{
			const int32 Instance = Mesh->AddInstance(FTransform(Parked), true);
			Mesh->SetCustomData(Instance, Hidden, false);
			FStreak& Streak = Streaks.AddDefaulted_GetRef();
			Streak.Mesh = MeshIndex;
			Streak.Index = Instance;
		}
		Mesh->MarkRenderStateDirty();
	}

	auto FillPool = [](UInstancedStaticMeshComponent* Mesh, UStaticMesh* Asset, TArray<FBit>& Bits, int32 Count)
	{
		Mesh->SetStaticMesh(Asset);
		Bits.SetNum(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Mesh->AddInstance(FTransform(FRotator::ZeroRotator, Parked, FVector::ZeroVector), true);
		}
	};
	FillPool(DustMesh, LoadNamed<UStaticMesh>(FXDir, TEXT("SM_SOWindDust")), Dust, DustPool);
	FillPool(PaperMesh, LoadNamed<UStaticMesh>(FXDir, TEXT("SM_SOWindPaper")), Paper, PaperPool);
	FillPool(SprayMesh, LoadNamed<UStaticMesh>(FXDir, TEXT("SM_SOSprayChunk")), Spray, SprayPool);
	CrestMesh->SetStaticMesh(LoadNamed<UStaticMesh>(FXDir, TEXT("SM_SOWaveCrest")));
	for (int32 Index = 0; Index < CrestCount; ++Index)
	{
		CrestMesh->AddInstance(FTransform(FRotator::ZeroRotator, Parked, FVector::ZeroVector), true);
	}

	WindAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOWindLoop")));
	GustRiseAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOGustRise")));
	GustBlowAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOGustBlow")));
	WaveApproachAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOWaveApproach")));
	WaveCrashAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOWaveCrash")));
	WindAudio->SetVolumeMultiplier(0.001f);
	WindAudio->Play();

	FindWorldActors();
}

void ASOHazardFX::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ASOWindDirector* Wind = WindDirector.Get())
	{
		Wind->OnGustWarning.RemoveDynamic(this, &ASOHazardFX::HandleGustWarning);
		Wind->OnGustStarted.RemoveDynamic(this, &ASOHazardFX::HandleGustStarted);
	}
	if (ASOWaveDirector* Wave = WaveDirector.Get())
	{
		Wave->OnWaveWarning.RemoveDynamic(this, &ASOHazardFX::HandleWaveWarning);
		Wave->OnWaveHit.RemoveDynamic(this, &ASOHazardFX::HandleWaveHit);
	}
	Super::EndPlay(EndPlayReason);
}

void ASOHazardFX::FindWorldActors()
{
	UWorld* World = GetWorld();
	if (!WindDirector.IsValid())
	{
		TActorIterator<ASOWindDirector> It(World);
		if (It)
		{
			WindDirector = *It;
			WindBox = It->FindComponentByClass<UBoxComponent>();
			It->OnGustWarning.AddUniqueDynamic(this, &ASOHazardFX::HandleGustWarning);
			It->OnGustStarted.AddUniqueDynamic(this, &ASOHazardFX::HandleGustStarted);
		}
	}
	if (!WaveDirector.IsValid())
	{
		TActorIterator<ASOWaveDirector> It(World);
		if (It)
		{
			WaveDirector = *It;
			WaveBox = It->FindComponentByClass<UBoxComponent>();
			It->OnWaveWarning.AddUniqueDynamic(this, &ASOHazardFX::HandleWaveWarning);
			It->OnWaveHit.AddUniqueDynamic(this, &ASOHazardFX::HandleWaveHit);
		}
	}
	if (!WaterRise.IsValid())
	{
		TActorIterator<ASOWaterRise> It(World);
		if (It)
		{
			WaterRise = *It;
		}
	}
}

bool ASOHazardFX::GetView(FVector& OutLocation, FRotator& OutRotation, APawn*& OutPawn) const
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->IsLocalController())
	{
		return false;
	}
	PC->GetPlayerViewPoint(OutLocation, OutRotation);
	OutPawn = PC->GetPawn();
	return true;
}

bool ASOHazardFX::IsInBox(const UBoxComponent* Box, const FVector& Location)
{
	if (!Box)
	{
		return true;
	}
	const FVector Local = Box->GetComponentTransform().InverseTransformPosition(Location);
	const FVector Extent = Box->GetUnscaledBoxExtent();
	return FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y && FMath::Abs(Local.Z) <= Extent.Z;
}

bool ASOHazardFX::IsIdle(float Now) const
{
	// 바람 연출은 돌풍 경고~돌풍 동안만 하므로 바람 세기와 상관없이 돌풍이 없으면 쉰다
	return ActiveStreaks == 0 && ActiveBits == 0 && !bWaveActive
		&& Now >= GustEnd && Now >= GustWarnEnd && PreviewGustAt < 0.f && PreviewWaveHitAt < 0.f
		&& WindVolume < 0.002f;
}

void ASOHazardFX::SetMeshesShown(bool bShow)
{
	if (bMeshesShown == bShow)
	{
		return;
	}
	bMeshesShown = bShow;
	for (UInstancedStaticMeshComponent* Mesh : RibbonMeshes)
	{
		Mesh->SetVisibility(bShow);
	}
	for (UInstancedStaticMeshComponent* Mesh : { DustMesh.Get(), PaperMesh.Get(), CrestMesh.Get(), SprayMesh.Get() })
	{
		Mesh->SetVisibility(bShow);
	}
}

void ASOHazardFX::SetFXHidden(bool bHide)
{
	bFXHidden = bHide;
	SetMeshesShown(!bHide);
	for (UAudioComponent* Audio : { WindAudio.Get(), GustRiseAudio.Get(), GustBlowAudio.Get(), WaveApproachAudio.Get(), WaveCrashAudio.Get() })
	{
		if (bHide)
		{
			Audio->Stop();
		}
	}
	if (!bHide && WindAudio->Sound)
	{
		WindAudio->SetVolumeMultiplier(0.001f);
		WindAudio->Play();
	}
}

float ASOHazardFX::CalcWindIntensity(const APawn* Pawn, float Now)
{
	const float Forced = CVarForceWind.GetValueOnGameThread();
	if (Forced > 0.f)
	{
		return Forced;
	}

	const ASOWindDirector* Wind = WindDirector.Get();
	const ASOGameState* GameState = GetWorld()->GetGameState<ASOGameState>();
	if (!Wind || !Pawn || !GameState || GameState->GetMatchPhase() != ESOMatchPhase::InProgress)
	{
		return 0.f;
	}

	const FVector Location = Pawn->GetActorLocation();
	if ((WaterRise.IsValid() && Location.Z < WaterRise->GetWaterZWithWave()) || !IsInBox(WindBox.Get(), Location))
	{
		return 0.f;
	}

	if (Now >= NextShelterCheck)
	{
		NextShelterCheck = Now + 0.25f;
		bSheltered = Wind->IsSheltered(Location, Pawn);
	}
	return Wind->GetWindScale(Location.Z) * (bSheltered ? ShelteredScale : 1.f);
}

void ASOHazardFX::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const float Now = GetWorld()->GetTimeSeconds();
	if (Now >= NextFindTime && (!WindDirector.IsValid() || !WaveDirector.IsValid() || !WaterRise.IsValid()))
	{
		NextFindTime = Now + 2.f;
		FindWorldActors();
	}

	// 측정용 순환 (so.FX.BenchCycle)
	const int32 BenchCycle = CVarBenchCycle.GetValueOnGameThread();
	GBenchMode = BenchCycle > 0 ? int32((GFrameCounter / uint64(BenchCycle)) % 3) : -1;
	if (GBenchMode >= 0)
	{
		CSV_CUSTOM_STAT(SOHazardFX, BenchMode, GBenchMode, ECsvCustomStatOp::Set);
	}
	// 화면에 나온 조각 수 (CSV 프로파일러가 기록 중일 때만 남는다)
	CSV_CUSTOM_STAT(SOHazardFX, ActiveStreaks, ActiveStreaks, ECsvCustomStatOp::Set);
	CSV_CUSTOM_STAT(SOHazardFX, ActiveBits, ActiveBits, ECsvCustomStatOp::Set);

	if (const int32 FloodCycle = CVarBenchFlood.GetValueOnGameThread())
	{
		const int32 FloodMode = int32((GFrameCounter / uint64(FloodCycle)) % 3);
		CSV_CUSTOM_STAT(SOHazardFX, BenchFlood, FloodMode, ECsvCustomStatOp::Set);
		if (UWaterSubsystem* Water = UWaterSubsystem::GetWaterSubsystem(GetWorld()))
		{
			// 50cm 를 기준으로 2cm 씩 흔든다 (수면이 한쪽으로 계속 오르지 않게)
			const bool bChange = FloodMode == 1 || (FloodMode == 2 && Now >= NextBenchFloodTime);
			if (bChange)
			{
				NextBenchFloodTime = Now + 0.25f;
				bBenchFloodUp = !bBenchFloodUp;
				Water->SetOceanFloodHeight(bBenchFloodUp ? 52.f : 50.f);
			}
		}
	}

	// 켜고 끈 프레임 비교용
	const bool bDisabled = GBenchMode >= 0 ? GBenchMode == 0 : CVarEnable.GetValueOnGameThread() == 0;
	if (bDisabled != bFXHidden)
	{
		SetFXHidden(bDisabled);
	}
	if (bDisabled)
	{
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	APawn* Pawn = nullptr;
	if (!GetView(ViewLocation, ViewRotation, Pawn))
	{
		return;
	}

	if (!CameraModifier.IsValid())
	{
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		if (APlayerCameraManager* Camera = PC ? PC->PlayerCameraManager : nullptr)
		{
			UCameraModifier* Found = Camera->FindCameraModifierByClass(USOHazardCameraModifier::StaticClass());
			CameraModifier = Cast<USOHazardCameraModifier>(Found ? Found : Camera->AddNewCameraModifier(USOHazardCameraModifier::StaticClass()));
		}
	}

	if (RibbonMaterial)
	{
		RibbonMaterial->SetScalarParameterValue(TEXT("Now"), Now);
	}

	// 테스트용 미리보기 (이 화면만)
	if (const int32 Preview = CVarPreviewHazard.GetValueOnGameThread())
	{
		CVarPreviewHazard->Set(0, ECVF_SetByConsole);  // 콘솔로 넣은 값은 SetByCode 로는 못 덮는다
		if (Preview == 1)
		{
			StartGustWarning(Now, 2.f);
			PreviewGustAt = Now + 2.f;
		}
		else if (Preview == 2)
		{
			float FeetZ = ViewLocation.Z - 150.f;
			if (const ACharacter* Character = Cast<ACharacter>(Pawn))
			{
				FeetZ = Character->GetActorLocation().Z - Character->GetSimpleCollisionHalfHeight();
			}
			StartWaveWarning(Now, 5.f, FeetZ + 250.f);
			PreviewWaveHitAt = Now + 5.f;
		}
	}
	if (PreviewGustAt >= 0.f && Now >= PreviewGustAt)
	{
		PreviewGustAt = -1.f;
		StartGust(Now, 3.f);
	}
	if (PreviewWaveHitAt >= 0.f && Now >= PreviewWaveHitAt)
	{
		PreviewWaveHitAt = -1.f;
		HitWave(Now, Pawn);
	}

	if (CVarHoldGust.GetValueOnGameThread() != 0 || (WindDirector.IsValid() && WindDirector->IsGustActive()))
	{
		GustEnd = FMath::Max(GustEnd, Now + 0.25f);
	}

	// 쉬는 중: 돌풍 구간도, 화면 조각도, 파도도 없다.
	// 바람 세기 계산(바람 막힘 트레이스 포함) 전에 끝내고, 조각 메시는 숨겨 렌더러 장면에서도 뺀다
	if (IsIdle(Now))
	{
		bWasIdle = true;
		SetMeshesShown(false);
		WindVolume = 0.f;
		if (WindAudio->IsPlaying() && WindAudio->VolumeMultiplier > 0.001f)
		{
			WindAudio->SetVolumeMultiplier(0.001f);
		}
		return;
	}
	SetMeshesShown(true);

	if (bWasIdle)
	{
		// 쉬는 동안 바람 막힘을 안 봤으니 깨어나면 바로 다시 본다
		NextShelterCheck = 0.f;
	}
	const float Intensity = CalcWindIntensity(Pawn, Now);
	if (bWasIdle)
	{
		// 깨어난 첫 프레임: 바람 세기를 지금 위치 값으로 바로 맞춘다 (0에서 천천히 올라오지 않게)
		bWasIdle = false;
		SmoothedIntensity = Intensity;
	}
	TickWind(DeltaSeconds, Now, ViewLocation, ViewRotation, Intensity);
	TickBits(Dust, DustMesh, DeltaSeconds, Now, 250.f);
	TickBits(Paper, PaperMesh, DeltaSeconds, Now, 120.f);
	TickBits(Spray, SprayMesh, DeltaSeconds, Now, 980.f);
	TickWave(Now, Pawn);
}

void ASOHazardFX::TickWind(float DeltaSeconds, float Now, const FVector& ViewLocation, const FRotator& ViewRotation, float Intensity)
{
	SmoothedIntensity = FMath::FInterpTo(SmoothedIntensity, Intensity, DeltaSeconds, 3.f);

	const bool bWarn = Now >= GustWarnStart && Now < GustWarnEnd;
	const float Ramp = bWarn ? FMath::Clamp((Now - GustWarnStart) / FMath::Max(GustWarnEnd - GustWarnStart, 0.1f), 0.f, 1.f) : 0.f;
	const bool bGust = Now < GustEnd;

	// 바람결은 돌풍 때만: 경고 동안 0에서 점점 늘고, 부는 동안 가장 많다 (평소 바람은 사람을 밀지 않는다)
	float RateMul = 0.f;
	float Speed = StreakSpeed + 350.f * SmoothedIntensity;
	float Width = 1.f;
	float Life = StreakLife;
	if (bWarn)
	{
		RateMul = 2.8f * Ramp;
		Width += 0.5f * Ramp;
	}
	if (bGust)
	{
		RateMul = 3.5f;
		Speed *= 2.f;
		Width = 1.35f;
		Life *= 0.75f;
	}

	StreakBudget = FMath::Min(StreakBudget + StreakRate * SmoothedIntensity * RateMul * DeltaSeconds, 4.f);
	while (StreakBudget >= 1.f)
	{
		StreakBudget -= 1.f;
		SpawnStreak(Now, ViewLocation, ViewRotation, Speed, Life, Width);
	}

	// UpdateInstanceTransform 이 바뀐 인스턴스만 GPU 로 올리도록 예약하므로 MarkRenderStateDirty 는 부르지 않는다
	bool bLegacyDirty[3] = { false, false, false };
	for (FStreak& Streak : Streaks)
	{
		if (ActiveStreaks == 0)
		{
			break;
		}
		if (!Streak.bActive)
		{
			continue;
		}
		UInstancedStaticMeshComponent* Mesh = RibbonMeshes[Streak.Mesh];
		bLegacyDirty[Streak.Mesh] = true;
		if (Now >= Streak.EndTime)
		{
			Streak.bActive = false;
			--ActiveStreaks;
			Mesh->UpdateInstanceTransform(Streak.Index, FTransform(Parked), true, false, true);
			Mesh->SetCustomDataValue(Streak.Index, 3, 0.f, false);
			continue;
		}
		Streak.Location += Streak.Velocity * DeltaSeconds;
		Mesh->UpdateInstanceTransform(Streak.Index, FTransform(Streak.Rotation, Streak.Location, Streak.Scale), true, false, true);
	}
	if (IsLegacyRenderDirty())
	{
		for (int32 MeshIndex = 0; MeshIndex < RibbonMeshes.Num(); ++MeshIndex)
		{
			if (bLegacyDirty[MeshIndex])
			{
				RibbonMeshes[MeshIndex]->MarkRenderStateDirty();
			}
		}
	}

	// 돌풍 조각: 부는 동안 많이, 경고 끝 무렵에 조금
	const FVector WindDir = WindDirector.IsValid() ? WindDirector->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector;
	const float BitRate = bGust ? 30.f : (bWarn ? 8.f * Ramp * Ramp : 0.f);
	DustBudget = FMath::Min(DustBudget + BitRate * FMath::Min(SmoothedIntensity, 1.f) * DeltaSeconds, 4.f);
	while (DustBudget >= 1.f)
	{
		DustBudget -= 1.f;
		const FRotator Yaw(0.f, ViewRotation.Yaw + FMath::FRandRange(-60.f, 60.f), 0.f);
		FVector Location = ViewLocation + Yaw.Vector() * FMath::FRandRange(200.f, 1400.f)
			+ FVector(0.f, 0.f, FMath::FRandRange(-120.f, 250.f)) - WindDir * 900.f;
		const FVector Side = FVector::CrossProduct(WindDir, FVector::UpVector);
		const FVector Velocity = WindDir * FMath::FRandRange(1300.f, 2000.f) + FVector(0.f, 0.f, FMath::FRandRange(50.f, 250.f))
			+ Side * FMath::FRandRange(-150.f, 150.f);
		if (FMath::FRand() < 0.25f)
		{
			SpawnBit(Paper, Now, Location, Velocity, FMath::FRandRange(1.4f, 2.f), FMath::FRandRange(1.f, 1.5f));
		}
		else
		{
			SpawnBit(Dust, Now, Location, Velocity, FMath::FRandRange(1.2f, 1.8f), FMath::FRandRange(0.8f, 1.6f));
		}
	}

	// 바람 소리도 돌풍 때만: 경고 동안 점점 커지고 부는 동안 가장 크다
	float TargetVolume = Intensity > 0.f ? FMath::Clamp(0.12f + 0.33f * SmoothedIntensity, 0.f, 0.8f) : 0.f;
	if (bGust)
	{
		TargetVolume *= 1.5f;
	}
	else if (bWarn)
	{
		TargetVolume *= 1.3f * Ramp;
	}
	else
	{
		TargetVolume = 0.f;
	}
	WindVolume = FMath::FInterpTo(WindVolume, TargetVolume, DeltaSeconds, 2.f);
	if (WindAudio->Sound)
	{
		if (!WindAudio->IsPlaying())
		{
			WindAudio->Play();
		}
		WindAudio->SetVolumeMultiplier(FMath::Max(WindVolume, 0.001f));
		WindAudio->SetPitchMultiplier(0.92f + 0.06f * SmoothedIntensity);
	}
}

void ASOHazardFX::SpawnStreak(float Now, const FVector& ViewLocation, const FRotator& ViewRotation, float Speed, float Life, float WidthMul)
{
	const int32 Start = FMath::RandRange(0, Streaks.Num() - 1);
	FStreak* Free = nullptr;
	for (int32 Step = 0; Step < Streaks.Num(); ++Step)
	{
		FStreak& Candidate = Streaks[(Start + Step) % Streaks.Num()];
		if (!Candidate.bActive)
		{
			Free = &Candidate;
			break;
		}
	}
	if (!Free)
	{
		return;
	}

	const FVector WindDir = WindDirector.IsValid() ? WindDirector->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector;
	const float LengthScale = FMath::FRandRange(0.7f, 1.3f);
	const FRotator Yaw(0.f, ViewRotation.Yaw + FMath::FRandRange(-55.f, 55.f), 0.f);
	const float Distance = FMath::Lerp(500.f, 1900.f, FMath::Sqrt(FMath::FRand()));
	FVector Location = ViewLocation + Yaw.Vector() * Distance + FVector(0.f, 0.f, FMath::FRandRange(-120.f, 380.f));
	// 화면 앞을 지나가도록 바람 위쪽에서 출발
	Location -= WindDir * (Speed * Life * 0.5f + RibbonLength * LengthScale * 0.5f);
	if (WaterRise.IsValid())
	{
		Location.Z = FMath::Max(Location.Z, WaterRise->GetWaterZWithWave() + 40.f);
	}

	Free->bActive = true;
	++ActiveStreaks;
	Free->EndTime = Now + Life + 0.05f;
	Free->Location = Location;
	Free->Velocity = WindDir * Speed * FMath::FRandRange(0.85f, 1.15f) + FVector(0.f, 0.f, FMath::FRandRange(-20.f, 20.f));
	Free->Rotation = FRotator(FMath::FRandRange(-5.f, 5.f), WindDir.Rotation().Yaw + FMath::FRandRange(-8.f, 8.f), FMath::FRand() < 0.5f ? 0.f : 180.f);
	Free->Scale = FVector(LengthScale, FMath::FRandRange(0.8f, 1.2f), FMath::FRandRange(0.8f, 1.2f));

	const float Data[7] = { Now, Life, WidthMul * FMath::FRandRange(0.8f, 1.2f), FMath::FRandRange(0.6f, 1.f), 0.f, 0.f, 0.f };
	UInstancedStaticMeshComponent* Mesh = RibbonMeshes[Free->Mesh];
	Mesh->SetCustomData(Free->Index, Data, false);
	Mesh->UpdateInstanceTransform(Free->Index, FTransform(Free->Rotation, Free->Location, Free->Scale), true, IsLegacyRenderDirty(), true);
}

void ASOHazardFX::SpawnBit(TArray<FBit>& Bits, float Now, const FVector& Location, const FVector& Velocity, float Life, float Scale)
{
	for (FBit& Bit : Bits)
	{
		if (!Bit.bActive)
		{
			Bit.bActive = true;
			++ActiveBits;
			Bit.EndTime = Now + Life;
			Bit.Location = Location;
			Bit.Velocity = Velocity;
			Bit.Rotation = FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f));
			Bit.Spin = FRotator(FMath::FRandRange(-500.f, 500.f), FMath::FRandRange(-500.f, 500.f), FMath::FRandRange(-500.f, 500.f));
			Bit.Scale = Scale;
			return;
		}
	}
}

void ASOHazardFX::TickBits(TArray<FBit>& Bits, UInstancedStaticMeshComponent* Mesh, float DeltaSeconds, float Now, float Gravity)
{
	if (ActiveBits == 0)
	{
		return;
	}
	bool bLegacyDirty = false;
	for (int32 Index = 0; Index < Bits.Num(); ++Index)
	{
		FBit& Bit = Bits[Index];
		if (!Bit.bActive)
		{
			continue;
		}
		bLegacyDirty = true;
		if (Now >= Bit.EndTime)
		{
			Bit.bActive = false;
			--ActiveBits;
			Mesh->UpdateInstanceTransform(Index, FTransform(FRotator::ZeroRotator, Parked, FVector::ZeroVector), true, false, true);
			continue;
		}
		Bit.Velocity.Z -= Gravity * DeltaSeconds;
		Bit.Location += Bit.Velocity * DeltaSeconds;
		Bit.Rotation += Bit.Spin * DeltaSeconds;
		// 사라지기 직전에 작아진다
		const float Shrink = FMath::Clamp((Bit.EndTime - Now) / 0.3f, 0.f, 1.f);
		Mesh->UpdateInstanceTransform(Index, FTransform(Bit.Rotation, Bit.Location, FVector(Bit.Scale * Shrink)), true, false, true);
	}
	if (bLegacyDirty && IsLegacyRenderDirty())
	{
		Mesh->MarkRenderStateDirty();
	}
}

void ASOHazardFX::TickWave(float Now, const APawn* Pawn)
{
	if (!bWaveActive)
	{
		return;
	}

	const float Since = Now - WaveHitTime;
	if (Since > 2.5f)
	{
		bWaveActive = false;
		for (int32 Index = 0; Index < CrestCount; ++Index)
		{
			CrestMesh->UpdateInstanceTransform(Index, FTransform(FRotator::ZeroRotator, Parked, FVector::ZeroVector), true, false, true);
		}
		return;
	}

	const FVector Dir = WaveDirector.IsValid() ? WaveDirector->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Dir);
	const FVector Center = Pawn ? Pawn->GetActorLocation() : GetActorLocation();
	const float WaterZ = WaterRise.IsValid() ? WaterRise->GetWaterZWithWave() : WaveCrestZ - 250.f;

	float TopZ;
	float ScaleZ;
	if (Since < 0.f)
	{
		// 다가오며 솟는다
		const float Warn = FMath::Clamp((Now - WaveWarnStart) / FMath::Max(WaveHitTime - WaveWarnStart, 0.1f), 0.f, 1.f);
		const float Grow = 0.35f + 0.65f * FMath::SmoothStep(0.f, 1.f, Warn);
		TopZ = FMath::Lerp(WaterZ, WaveCrestZ, Grow);
		ScaleZ = Grow;
	}
	else
	{
		// 지나간 뒤 가라앉는다
		const float Sink = Since / 2.5f;
		TopZ = FMath::Lerp(WaveCrestZ, WaterZ - 80.f, Sink);
		ScaleZ = 1.f - 0.5f * Sink;
	}

	// 마루 꼭대기가 맞는 순간에 내 위치를 지난다
	const FVector Along = Dir * (FVector::DotProduct(Center, Dir) + CrestSpeed * Since);
	const FVector Across = Right * FVector::DotProduct(Center, Right);
	const FRotator Rotation(0.f, Dir.Rotation().Yaw, 0.f);
	for (int32 Index = 0; Index < CrestCount; ++Index)
	{
		const float Offset = (Index - CrestCount / 2) * CrestWidth;
		FVector Location = Along + Across + Right * Offset;
		Location.Z = TopZ;
		CrestMesh->UpdateInstanceTransform(Index, FTransform(Rotation, Location, FVector(1.f, 1.f, ScaleZ)), true, false, true);
	}
	if (IsLegacyRenderDirty())
	{
		CrestMesh->MarkRenderStateDirty();
	}
}

void ASOHazardFX::HitWave(float Now, const APawn* Pawn)
{
	UE_LOG(LogTemp, Log, TEXT("[HazardFX] wave hit at %.2f"), Now);
	bWaveHit = true;
	WaveHitTime = Now;
	if (!bWaveActive)
	{
		// 경고를 못 받은 경우(늦게 들어옴 등)에도 마루는 지나가게
		bWaveActive = true;
		WaveWarnStart = Now - 0.1f;
	}
	WaveApproachAudio->FadeOut(0.3f, 0.f);

	bool bInRange = false;
	if (Pawn)
	{
		FVector Feet = Pawn->GetActorLocation();
		Feet.Z -= Pawn->GetSimpleCollisionHalfHeight();
		bInRange = Feet.Z <= WaveCrestZ && (!WaveDirector.IsValid() || IsInBox(WaveBox.Get(), Feet));
	}

	if (!bInRange)
	{
		PlayOnce(WaveCrashAudio, 0.45f);
		Shake(0.15f, 0.5f);
		return;
	}

	PlayOnce(WaveCrashAudio, 1.f);
	Shake(1.f, 0.9f);

	FVector ViewLocation;
	FRotator ViewRotation;
	APawn* ViewPawn = nullptr;
	if (!GetView(ViewLocation, ViewRotation, ViewPawn))
	{
		return;
	}
	const FVector Forward = ViewRotation.Vector();
	const FVector Right = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
	const FVector Dir = WaveDirector.IsValid() ? WaveDirector->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector;
	for (int32 Index = 0; Index < 40; ++Index)
	{
		const FVector Location = ViewLocation + Forward * FMath::FRandRange(140.f, 320.f) + Right * FMath::FRandRange(-200.f, 200.f)
			+ FVector(0.f, 0.f, FMath::FRandRange(-90.f, 30.f));
		const FVector Velocity = FVector(0.f, 0.f, FMath::FRandRange(250.f, 650.f)) + Dir * FMath::FRandRange(100.f, 500.f)
			+ Right * FMath::FRandRange(-250.f, 250.f);
		SpawnBit(Spray, Now, Location, Velocity, FMath::FRandRange(0.9f, 1.5f), FMath::FRandRange(0.4f, 1.3f));
	}
}

void ASOHazardFX::Shake(float Strength, float Duration)
{
	if (bFXHidden)
	{
		return;
	}
	if (USOHazardCameraModifier* Modifier = CameraModifier.Get())
	{
		Modifier->AddShake(Strength, Duration);
	}
}

void ASOHazardFX::PlayOnce(UAudioComponent* Audio, float Volume)
{
	if (Audio && Audio->Sound && !bFXHidden)
	{
		Audio->SetVolumeMultiplier(Volume);
		Audio->Play();
	}
}

void ASOHazardFX::HandleGustWarning(int32 GustIndex, double StartServerTime, float RemainingTime)
{
	StartGustWarning(GetWorld()->GetTimeSeconds(), RemainingTime);
}

void ASOHazardFX::HandleGustStarted(int32 GustIndex)
{
	StartGust(GetWorld()->GetTimeSeconds(), 3.f);
}

void ASOHazardFX::HandleWaveWarning(int32 WaveIndex, double HitServerTime, float RemainingTime, float CrestZ)
{
	StartWaveWarning(GetWorld()->GetTimeSeconds(), RemainingTime, CrestZ);
}

void ASOHazardFX::HandleWaveHit(int32 WaveIndex, float CrestZ)
{
	WaveCrestZ = CrestZ;
	FVector ViewLocation;
	FRotator ViewRotation;
	APawn* Pawn = nullptr;
	GetView(ViewLocation, ViewRotation, Pawn);
	HitWave(GetWorld()->GetTimeSeconds(), Pawn);
}

void ASOHazardFX::StartGustWarning(float Now, float Remaining)
{
	UE_LOG(LogTemp, Log, TEXT("[HazardFX] gust warning at %.2f (%.1fs)"), Now, Remaining);
	GustWarnStart = Now;
	GustWarnEnd = Now + FMath::Max(Remaining, 0.1f);
	PlayOnce(GustRiseAudio, 0.8f);
}

void ASOHazardFX::StartGust(float Now, float Duration)
{
	UE_LOG(LogTemp, Log, TEXT("[HazardFX] gust at %.2f for %.1fs"), Now, Duration);
	GustEnd = Now + Duration;
	GustWarnEnd = FMath::Min(GustWarnEnd, Now);
	const bool bExposed = SmoothedIntensity > 0.05f;
	PlayOnce(GustBlowAudio, bExposed ? 1.f : 0.4f);
	if (bExposed)
	{
		Shake(0.35f, Duration);
	}
}

void ASOHazardFX::StartWaveWarning(float Now, float Remaining, float CrestZ)
{
	UE_LOG(LogTemp, Log, TEXT("[HazardFX] wave warning at %.2f (%.1fs) crest %.0f"), Now, Remaining, CrestZ);
	bWaveActive = true;
	bWaveHit = false;
	WaveWarnStart = Now;
	WaveHitTime = Now + FMath::Max(Remaining, 0.1f);
	WaveCrestZ = CrestZ;
	PlayOnce(WaveApproachAudio, 0.9f);
}
