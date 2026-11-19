// ============================================================================
// SOHazardFX.h
//
// [역할]
//   바람·돌풍을 눈과 귀로 알려주는 로컬 연출 액터. 화면마다 하나씩, 복제하지 않는다.
//   USOHazardFXSubsystem 이 게임 월드(데디케이티드 서버 제외)에 띄운다. 게임 규칙은 건드리지 않고
//   ASOWindDirector / ASOWaterRise 의 공개 상태와 이벤트만 읽는다.
//
//   바람결  : 카메라를 향해 펼쳐지는 흰 리본(M_SOWindRibbon)이 바람을 따라 흘러간다.
//             내 높이의 바람 배율이 클수록 많고 빠르며, 바람이 막힌 곳에선 옅어진다.
//   돌풍    : 경고 동안 바람결이 늘고 굵어지며 휘파람 소리가 커진다. 부는 동안 바람결이 촘촘해지고
//             먼지·종잇조각이 날리며 화면이 살짝 흔들린다.
//
// [테스트] (치트 콘솔 변수)
//   so.FX.PreviewHazard 1 = 돌풍(경고 2초 → 3초)
//   so.FX.ForceWind <배율> = 경기 중이 아니어도 바람결을 이 배율로 보여준다 (0 = 끔)
//   so.FX.Enable 0 = 이 연출을 통째로 끈다 (켜고 끈 프레임 비교용, 1 = 켬)
//   so.FX.HoldGust 1 = 돌풍이 계속 부는 상태 유지 (측정용, 조각이 가장 많은 상황)
//   so.FX.LegacyRenderDirty 1 = 수정 전처럼 매 프레임 렌더 프록시 재생성 (측정용 비교군)
//   측정: Scripts/FX/BenchHazardFX.sh
//
// [성능]
//   조각 위치는 UpdateInstanceTransform 만으로 바뀐 인스턴스만 GPU 로 올라간다.
//   MarkRenderStateDirty 는 렌더 프록시를 통째로 다시 만들므로 매 프레임 부르지 않는다.
//   바람이 없고 조각도 없으면 Tick 은 상태만 확인하고 끝난다.
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SOHazardFX.generated.h"

class ASOWaterRise;
class ASOWindDirector;
class UAudioComponent;
class UBoxComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class USOHazardCameraModifier;
class USoundBase;

UCLASS(NotPlaceable, Transient)
class CH4_API ASOHazardFX : public AActor
{
	GENERATED_BODY()

public:
	ASOHazardFX();

	virtual void Tick(float DeltaSeconds) override;

	// 바람결 (스폰 수/초는 바람 배율 1 기준)
	UPROPERTY(EditAnywhere, Category = "Wind")
	float StreakRate = 7.f;

	UPROPERTY(EditAnywhere, Category = "Wind")
	float StreakSpeed = 700.f;

	UPROPERTY(EditAnywhere, Category = "Wind")
	float StreakLife = 1.7f;

	// 바람이 막힌 곳에서 남기는 비율
	UPROPERTY(EditAnywhere, Category = "Wind")
	float ShelteredScale = 0.3f;


protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FStreak
	{
		int32 Mesh = 0;
		int32 Index = 0;
		bool bActive = false;
		float EndTime = 0.f;
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FVector Scale = FVector::OneVector;
	};

	struct FBit
	{
		bool bActive = false;
		float EndTime = 0.f;
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FRotator Spin = FRotator::ZeroRotator;
		float Scale = 1.f;
	};

	void FindWorldActors();
	bool GetView(FVector& OutLocation, FRotator& OutRotation, APawn*& OutPawn) const;
	float CalcWindIntensity(const APawn* Pawn, float Now);
	static bool IsInBox(const UBoxComponent* Box, const FVector& Location);
	bool IsIdle(float Now) const;
	void SetFXHidden(bool bHide);

	void TickWind(float DeltaSeconds, float Now, const FVector& ViewLocation, const FRotator& ViewRotation, float Intensity);
	void SpawnStreak(float Now, const FVector& ViewLocation, const FRotator& ViewRotation, float Speed, float Life, float WidthMul);
	void TickBits(TArray<FBit>& Bits, UInstancedStaticMeshComponent* Mesh, float DeltaSeconds, float Now, float Gravity);
	void SpawnBit(TArray<FBit>& Bits, float Now, const FVector& Location, const FVector& Velocity, float Life, float Scale);

	void Shake(float Strength, float Duration);
	void PlayOnce(UAudioComponent* Audio, float Volume);

	UFUNCTION()
	void HandleGustWarning(int32 GustIndex, double StartServerTime, float RemainingTime);

	UFUNCTION()
	void HandleGustStarted(int32 GustIndex);

	void StartGustWarning(float Now, float Remaining);
	void StartGust(float Now, float Duration);

	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> RibbonMeshes;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> DustMesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> PaperMesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAudioComponent> WindAudio;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAudioComponent> GustRiseAudio;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAudioComponent> GustBlowAudio;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RibbonMaterial;

	TWeakObjectPtr<ASOWindDirector> WindDirector;
	TWeakObjectPtr<ASOWaterRise> WaterRise;
	TWeakObjectPtr<USOHazardCameraModifier> CameraModifier;
	// 영역 박스는 디렉터를 찾을 때 한 번만 찾아 둔다 (없으면 맵 전체)
	TWeakObjectPtr<UBoxComponent> WindBox;
	float NextFindTime = 0.f;

	// 화면에 나와 있는 조각 수 (0 이면 매 프레임 갱신을 건너뛴다)
	int32 ActiveStreaks = 0;
	int32 ActiveBits = 0;
	// so.FX.Enable 0 으로 숨긴 상태
	bool bFXHidden = false;

	TArray<FStreak> Streaks;
	TArray<FBit> Dust;
	TArray<FBit> Paper;
	float StreakBudget = 0.f;
	float DustBudget = 0.f;

	// 바람 막힘은 0.25초마다 다시 본다
	float NextShelterCheck = 0.f;
	bool bSheltered = false;
	float SmoothedIntensity = 0.f;
	float WindVolume = 0.f;

	// 돌풍 (이벤트 또는 미리보기로 시작, 로컬 시계 기준)
	float GustWarnStart = -1.f;
	float GustWarnEnd = -1.f;
	float GustEnd = -1.f;
	float PreviewGustAt = -1.f;

};
