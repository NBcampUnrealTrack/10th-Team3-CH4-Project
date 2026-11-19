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
#include "Sound/SoundBase.h"
#include "../Environment/SOWaterRise.h"
#include "../Environment/SOWindDirector.h"
#include "../GameMode/SOGameState.h"
#include "../GameMode/SOMatchState.h"

CSV_DEFINE_CATEGORY(SOHazardFX, true);

namespace
{
	TAutoConsoleVariable<int32> CVarPreviewHazard(
		TEXT("so.FX.PreviewHazard"), 0,
		TEXT("Preview hazard FX once on this screen. 1 = gust (2s warning, 3s gust)."),
		ECVF_Cheat);

	TAutoConsoleVariable<float> CVarForceWind(
		TEXT("so.FX.ForceWind"), 0.f,
		TEXT("Show wind streaks at this wind scale even outside a match (0 = off)."),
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


	bool IsLegacyRenderDirty()
	{
		return GBenchMode >= 0 ? GBenchMode == 1 : CVarLegacyRenderDirty.GetValueOnGameThread() != 0;
	}

	constexpr int32 RibbonPool = 28;
	constexpr int32 DustPool = 50;
	constexpr int32 PaperPool = 20;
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

	WindAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOWindLoop")));
	GustRiseAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOGustRise")));
	GustBlowAudio->SetSound(LoadNamed<USoundBase>(AudioDir, TEXT("SW_SOGustBlow")));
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
	return ActiveStreaks == 0 && ActiveBits == 0
		&& Now >= GustEnd && Now >= GustWarnEnd && PreviewGustAt < 0.f
		&& SmoothedIntensity < 0.01f && WindVolume < 0.002f;
}

void ASOHazardFX::SetFXHidden(bool bHide)
{
	bFXHidden = bHide;
	for (UInstancedStaticMeshComponent* Mesh : RibbonMeshes)
	{
		Mesh->SetVisibility(!bHide);
	}
	for (UInstancedStaticMeshComponent* Mesh : { DustMesh.Get(), PaperMesh.Get() })
	{
		Mesh->SetVisibility(!bHide);
	}
	for (UAudioComponent* Audio : { WindAudio.Get(), GustRiseAudio.Get(), GustBlowAudio.Get() })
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
	if (Now >= NextFindTime && (!WindDirector.IsValid() || !WaterRise.IsValid()))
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
		CSV_CUSTOM_STAT(SOHazardFX, ActiveStreaks, ActiveStreaks, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(SOHazardFX, ActiveBits, ActiveBits, ECsvCustomStatOp::Set);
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
	}
	if (PreviewGustAt >= 0.f && Now >= PreviewGustAt)
	{
		PreviewGustAt = -1.f;
		StartGust(Now, 3.f);
	}

	if (CVarHoldGust.GetValueOnGameThread() != 0 || (WindDirector.IsValid() && WindDirector->IsGustActive()))
	{
		GustEnd = FMath::Max(GustEnd, Now + 0.25f);
	}

	const float Intensity = CalcWindIntensity(Pawn, Now);
	if (Intensity <= 0.f && IsIdle(Now))
	{
		// 바람도, 날리는 조각도, 파도도 없다: 소리만 꺼 두고 끝
		SmoothedIntensity = 0.f;
		WindVolume = 0.f;
		if (WindAudio->IsPlaying() && WindAudio->VolumeMultiplier > 0.001f)
		{
			WindAudio->SetVolumeMultiplier(0.001f);
		}
		return;
	}
	TickWind(DeltaSeconds, Now, ViewLocation, ViewRotation, Intensity);
	TickBits(Dust, DustMesh, DeltaSeconds, Now, 250.f);
	TickBits(Paper, PaperMesh, DeltaSeconds, Now, 120.f);
}

void ASOHazardFX::TickWind(float DeltaSeconds, float Now, const FVector& ViewLocation, const FRotator& ViewRotation, float Intensity)
{
	SmoothedIntensity = FMath::FInterpTo(SmoothedIntensity, Intensity, DeltaSeconds, 3.f);

	const bool bWarn = Now >= GustWarnStart && Now < GustWarnEnd;
	const float Ramp = bWarn ? FMath::Clamp((Now - GustWarnStart) / FMath::Max(GustWarnEnd - GustWarnStart, 0.1f), 0.f, 1.f) : 0.f;
	const bool bGust = Now < GustEnd;

	float RateMul = 1.f;
	float Speed = StreakSpeed + 350.f * SmoothedIntensity;
	float Width = 1.f;
	float Life = StreakLife;
	if (bWarn)
	{
		RateMul *= 1.f + 1.8f * Ramp;
		Width += 0.5f * Ramp;
	}
	if (bGust)
	{
		RateMul *= 3.5f;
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

	// 기본 바람 소리 (돌풍·경고 때 커진다)
	float TargetVolume = Intensity > 0.f ? FMath::Clamp(0.12f + 0.33f * SmoothedIntensity, 0.f, 0.8f) : 0.f;
	if (bGust)
	{
		TargetVolume *= 1.5f;
	}
	else if (bWarn)
	{
		TargetVolume *= 1.f + 0.3f * Ramp;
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

