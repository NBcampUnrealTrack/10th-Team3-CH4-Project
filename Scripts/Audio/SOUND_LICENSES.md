# 효과음 출처와 라이선스

| 에셋 | 원본 | 출처 | 라이선스 | 출처 표기 |
|---|---|---|---|---|
| `SW_SOWindLoop` | Winter wind loop (한 바퀴 12.28초만 사용) | https://mixkit.co/free-sound-effects/wind/ | Mixkit Sound Effects Free License | 불필요 |
| `SW_SOGustRise` | Transition windy swoosh | https://mixkit.co/free-sound-effects/wind/ | Mixkit Sound Effects Free License | 불필요 |
| `SW_SOGustBlow` | Dark storm wind | https://mixkit.co/free-sound-effects/wind/ | Mixkit Sound Effects Free License | 불필요 |
| `SW_SOWaveApproach` | Sea coast breaking waves (5초 발췌) | https://mixkit.co/free-sound-effects/ocean/ | Mixkit Sound Effects Free License | 불필요 |
| `SW_SOWaveCrash` | Sea coast breaking waves (3.5초 발췌) | https://mixkit.co/free-sound-effects/ocean/ | Mixkit Sound Effects Free License | 불필요 |

라이선스 원문: https://mixkit.co/license/modal/sfxFree/

## 바꾸는 방법
1. 슬롯 폴더 구조(`<폴더>/SW_SOWindLoop/*.wav` …)로 음원을 둔다.
2. `python -I Scripts/Audio/PrepareHazardSounds.py <폴더> CH4/Saved/Audio/HazardReal` 를 실행한다. 형식 변환, 반복음 자르기, 음량 맞추기를 한다.
3. 에디터를 닫고 `ImportHazardSounds.py` 를 실행한다.
4. 이 표를 갱신한다.

`BuildHazardSounds.py` 는 예전 임시 합성음 생성기야. 다시 실행하면 진짜 음원을 덮어쓰니 실행하지 마.

# 게임·시네마틱 소리 (2026-11-20)

원본은 `CH4/Saved/Audio/Downloads/` 에 있다 (저장소에는 올리지 않음). 다듬기: `PrepareGameSounds.py`, 가져오기: `ImportGameSounds.py`, 시네마틱 배치: `Scripts/Cinematics/AddCinematicAudio.py`.

## Mixkit 효과음 (Mixkit Sound Effects Free License, 게임 사용 가능, 출처 표기 불필요)
원본 주소: `https://mixkit.co/free-sound-effects/` (번호 = `assets.mixkit.co/active_storage/sfx/<번호>/<번호>.wav`)

| 에셋 | Mixkit 번호 · 이름 |
|---|---|
| `SW_SOSplash` | 1180 Jump into the water |
| `SW_SOFallGrunt` | 2197 Man in pain |
| `SW_SOJump` | 2605 Quick air woosh |
| `SW_SOLand` | 757 Falling hit |
| `SW_SOToolEquip`, `SW_SOToolReload` | 2858 Gear metallic lock sound |
| `SW_SONailShot` | 817 Garage pneumatic screwer (0.45초) |
| `SW_SOBondSprayLoop` | 1890 Air freshener spray (반복 구간) |
| `SW_SOPlankJoin` | 830 Hammer hit on wood |
| `SW_SOPlankDismantle` | 3157 Creaky wooden scrap |
| `SW_SOUIClick`, `SW_SOTutorialStep` | 2568 Cool interface click tone |
| `SW_SOUIHover` | 1113 Mouse click close |
| `SW_SONotice` | 2870 Correct answer tone |
| `SW_SOTutorialDone` | 600 Achievement bell |
| `SW_SOMatchStart` | 615 Police short whistle |
| `SW_SOMatchFail` | 2024 Losing piano |
| `SW_SOMatchClear` | 2059 Game level completed |
| `SW_SOCineGasp` | 966 Male astonished gasp |
| `SW_SOCinePanting` | 379 Male scared effort breathing |
| `SW_SOCineCheerA` / `B` | 2012 Males yes victory / 2011 Male voice cheer victory |
| `SW_SOCineSeaLoop` | 1194 Rough sea waves loop (20초 반복 구간) |
| `SW_SOCineWaveImpact` | 781 Cinematic impact waves |
| `SW_SOCineHeli` | 2700 Helicopter flying in the sky |
| `SW_SOCineFlareLaunch` | 2990 Firework whoosh explosion |
| `SW_SOCineFlareBurn` | 1329 Campfire burning crackles (반복 구간) |
| `SW_SOCineDig` | 1918 Garden shovel stab |
| `SW_SOCineSite` | 803 Construction place machinery ambience (24초 반복 구간) |

주의: Mixkit **음악**(Stock Music Free License)은 게임에 쓸 수 없다. 효과음만 쓴다.

## Kenney Impact Sounds (CC0, https://kenney.nl/assets/impact-sounds)
| 에셋 | 원본 |
|---|---|
| `SW_SOFootstep_0~4` | footstep_concrete_000~004 |
| `SW_SOPlankPickup_0~2` | impactWood_light_000~002 |
| `SW_SOPlankDrop_0~2` | impactPlank_medium_000~002 |
| `SW_SOClimbGrab_0~2` | impactMetal_light_000~002 |

## 배경음악 (OpenGameArt, CC0)
| 에셋 | 곡 | 출처 |
|---|---|---|
| `SW_SOMusicMenu` | Sideways City (loop) - Zane Little Music | https://opengameart.org/content/sideways-city |
| `SW_SOMusicMatch` | Children's March Theme - Cleyton Kauffman | https://opengameart.org/content/childrens-march-theme |

CC0 라 표기 의무는 없지만, 작곡가가 크레딧을 부탁했으므로 엔딩·크레딧 화면이 생기면 이름을 넣는다.
