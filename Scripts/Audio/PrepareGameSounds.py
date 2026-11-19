"""받아 온 Mixkit 효과음을 게임·시네마틱 슬롯 이름의 wav 로 다듬는다 (언리얼 없이 파이썬으로 실행).

입력: Mixkit 번호 이름의 wav 가 든 폴더 (<번호>.wav)
출력: <출력>/Game/SW_SO*.wav, <출력>/Cinematic/SW_SOCine*.wav

하는 일:
  - 필요한 구간만 자른다 (시작·길이).
  - 3D 로 들리는 소리(캐릭터·판자·공구)는 모노로 합친다. 언리얼은 스테레오 소리를 위치에 따라 줄이지 않는다.
  - 한 번 재생: 앞뒤를 짧게 페이드. 반복음: 끝과 시작을 겹쳐(크로스페이드) 이음매 없이 돈다.
  - 음량을 목표 RMS 로 맞춘다. 피크는 -1dB 를 넘지 않는다.

실행:
  <UE>/Engine/Binaries/ThirdParty/Python3/Win64/python.exe -I Scripts/Audio/PrepareGameSounds.py <입력 폴더> CH4/Saved/Audio/GameReal
그다음 에디터를 닫고 ImportGameSounds.py 로 언리얼에 가져온다.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PrepareHazardSounds import load, save, db, stats, fade, PEAK_LIMIT_DB  # noqa: E402

# 슬롯: (폴더, Mixkit 번호, 시작초, 길이초(None=끝까지), 반복, 모노, 목표 RMS dB)
SLOTS = {
    # 캐릭터
    'SW_SOSplash':          ('Game', 1180, 0.0, 1.8, False, True, -16.0),
    'SW_SOFallGrunt':       ('Game', 2197, 0.0, None, False, True, -18.0),
    'SW_SOJump':            ('Game', 2605, 0.0, 0.6, False, True, -20.0),
    'SW_SOLand':            ('Game', 757, 0.0, 0.8, False, True, -18.0),
    # 공구
    'SW_SOToolEquip':       ('Game', 2858, 0.0, 0.6, False, True, -20.0),
    'SW_SOToolReload':      ('Game', 2858, 0.0, 0.6, False, True, -22.0),
    'SW_SONailShot':        ('Game', 817, 0.0, 0.45, False, True, -16.0),
    'SW_SOBondSprayLoop':   ('Game', 1890, 0.25, 1.1, True, True, -22.0),
    # 판자
    'SW_SOPlankJoin':       ('Game', 830, 0.0, None, False, True, -16.0),
    'SW_SOPlankDismantle':  ('Game', 3157, 0.0, 1.6, False, True, -19.0),
    # UI·알림 (2D, 스테레오 유지)
    'SW_SOUIClick':         ('Game', 2568, 0.0, None, False, False, -24.0),
    'SW_SOUIHover':         ('Game', 1113, 0.0, 0.2, False, False, -32.0),
    'SW_SONotice':          ('Game', 2870, 0.0, 1.2, False, False, -22.0),
    'SW_SOTutorialStep':    ('Game', 2568, 0.0, None, False, False, -22.0),
    'SW_SOTutorialDone':    ('Game', 600, 0.0, None, False, False, -21.0),
    'SW_SOMatchStart':      ('Game', 615, 0.0, None, False, False, -19.0),
    'SW_SOMatchFail':       ('Game', 2024, 0.0, None, False, False, -19.0),
    'SW_SOMatchClear':      ('Game', 2059, 0.0, None, False, False, -19.0),
    # 시네마틱 (시퀀스 오디오 트랙, 2D 스테레오)
    'SW_SOCineGasp':        ('Cinematic', 966, 0.0, None, False, False, -18.0),
    'SW_SOCinePanting':     ('Cinematic', 379, 0.0, 6.0, False, False, -21.0),
    'SW_SOCineCheerA':      ('Cinematic', 2012, 0.0, None, False, False, -17.0),
    'SW_SOCineCheerB':      ('Cinematic', 2011, 0.0, None, False, False, -17.0),
    'SW_SOCineSeaLoop':     ('Cinematic', 1194, 5.0, 20.0, True, False, -20.0),
    'SW_SOCineWaveImpact':  ('Cinematic', 781, 0.0, None, False, False, -15.0),
    'SW_SOCineHeli':        ('Cinematic', 2700, 0.0, None, False, False, -18.0),
    'SW_SOCineFlareLaunch': ('Cinematic', 2990, 0.0, None, False, False, -17.0),
    'SW_SOCineFlareBurn':   ('Cinematic', 1329, 1.0, 10.0, True, False, -22.0),
    'SW_SOCineDig':         ('Cinematic', 1918, 0.0, None, False, False, -18.0),
    'SW_SOCineSite':        ('Cinematic', 803, 10.0, 24.0, True, False, -26.0),
}
LOOP_CROSSFADE = 0.25  # 초
# 음 높이 (1 보다 작으면 낮고 무겁게, 그만큼 길어진다). 재생 속도를 바꾸는 방식
PITCH = {'SW_SOJump': 0.7}


def make_loop(chans, rate):
    # 끝 X초를 앞 X초에 겹쳐 섞고, 겹친 끝부분은 잘라 낸다 → 마지막 샘플 다음이 자연스럽게 처음으로 이어진다
    x = min(int(LOOP_CROSSFADE * rate), len(chans[0]) // 4)
    out = []
    for c in chans:
        body = c[:len(c) - x]
        tail = c[len(c) - x:]
        for k in range(x):
            t = k / x
            body[k] = body[k] * t + tail[k] * (1 - t)
        out.append(body)
    return out


def main(src, dst):
    for slot, (folder, sid, start, length, looping, mono, target_rms) in SLOTS.items():
        path = os.path.join(src, '%d.wav' % sid)
        if not os.path.exists(path):
            print('%-22s 원본 %d.wav 없음 (건너뜀)' % (slot, sid))
            continue
        rate, chans = load(path)
        a = int(start * rate)
        b = len(chans[0]) if length is None else min(len(chans[0]), a + int((length + (LOOP_CROSSFADE if looping else 0)) * rate))
        chans = [c[a:b] for c in chans]
        if mono and len(chans) > 1:
            chans = [[sum(v) / len(chans) for v in zip(*chans)]]
        if looping:
            chans = make_loop(chans, rate)
        else:
            fade(chans, rate, 0.004 if start == 0 else 0.02, 0.06)
        peak, rms = stats(chans)
        gain_db = min(target_rms - db(rms), PEAK_LIMIT_DB - db(peak))
        g = 10 ** (gain_db / 20)
        chans = [[v * g for v in c] for c in chans]
        os.makedirs(os.path.join(dst, folder), exist_ok=True)
        save(os.path.join(dst, folder, slot + '.wav'), int(rate * PITCH.get(slot, 1.0)), chans)
        peak, rms = stats(chans)
        print('%-22s %5d  %5.2f초 %s%s  %+5.1fdB → 피크 %5.1f RMS %5.1f' % (
            slot, sid, len(chans[0]) / rate, '모노' if len(chans) == 1 else '스테레오', ' 반복' if looping else '',
            gain_db, db(peak), db(rms)))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
