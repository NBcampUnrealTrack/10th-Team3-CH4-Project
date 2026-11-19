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
