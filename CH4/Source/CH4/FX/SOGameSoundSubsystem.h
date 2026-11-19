// ============================================================================
// SOGameSoundSubsystem.h
//
// [역할]
//   게임 소리를 한곳에서 낸다. 캐릭터·판자·공구 코드를 건드리지 않고, 복제된 상태가 바뀌는 순간을 보고 소리를 낸다.
//   - 캐릭터: 발소리, 점프, 착지, 파이프 등반, 쓰러짐(물에 빠짐)
//   - 공구: 본드건·네일건 꺼내기, 못 발사(탄창이 줄면), 본드 분사(분사 중 반복음)
//   - 판자: 들기, 놓기, 붙음
//   - 경기: 시작·실패·탈출 알림음, 배경음악(메뉴·경기)
//   - UI: 버튼 소리는 SOUI::ApplyButtonSounds 가 버튼 스타일에 넣는다
//
// [에셋]
//   /Game/Stick_On/Audio/Game/SW_SO* (이름은 SOGameSound::Slot). 에셋이 없으면 그 소리만 조용히 빠진다.
//   음원 출처는 Scripts/Audio/SOUND_LICENSES.md
//
// [네트워크]
//   화면이 있는 곳(리슨 서버·클라이언트)에서만 돈다. 데디케이티드 서버에는 생기지 않는다.
//
// [조절] (콘솔 변수)
//   so.Sound.Volume 1     게임 효과음 전체 크기
//   so.Sound.Music 1      배경음악 크기 (0 이면 끔)
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameMode/SOMatchState.h"
#include "SOGameSoundSubsystem.generated.h"

class ACharacter;
class ASOMaterial;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;
enum class EMaterialState : uint8;

namespace SOGameSound
{
	// 에셋 이름 = /Game/Stick_On/Audio/Game/<이름>
	CH4_API USoundBase* Load(const TCHAR* Name);
}

UCLASS()
class CH4_API USOGameSoundSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// 화면 가운데 알림 같은 2D 소리 (UI 쪽에서 부른다)
	void PlayUISound(const TCHAR* Name, float Volume = 1.f);

private:
	struct FCharacterTrack
	{
		bool bFalling = false;
		bool bClimbing = false;
		bool bDead = false;
		bool bBondEquipped = false;
		bool bNailEquipped = false;
		int32 NailMagazine = -1;
		float LastVelocityZ = 0.f;
		float StrideDistance = 0.f;
		float ClimbDistance = 0.f;
		FVector LastLocation = FVector::ZeroVector;
		TWeakObjectPtr<UAudioComponent> SprayLoop;
	};

	void UpdateCharacter(ACharacter* Character, FCharacterTrack& Track, float DeltaTime);
	void UpdateMaterials();
	void UpdateMatch();
	void UpdateMusic(float DeltaTime);

	void PlayAt(const TCHAR* Name, const FVector& Location, float Volume, float PitchJitter = 0.06f);

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> WorldAttenuation;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> MusicComponent;

	TMap<TWeakObjectPtr<ACharacter>, FCharacterTrack> Characters;
	TMap<TWeakObjectPtr<ASOMaterial>, EMaterialState> MaterialStates;
	float MaterialScanTimer = 0.f;
	bool bMaterialBaselineTaken = false;

	ESOMatchPhase LastPhase = ESOMatchPhase::None;
	FName PlayingMusic = NAME_None;
	bool bMenuWorld = false;
};
