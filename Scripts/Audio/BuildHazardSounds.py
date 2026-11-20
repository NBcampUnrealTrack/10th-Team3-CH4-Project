"""바람·돌풍·파도 효과음 (외부 음원 없이 노이즈를 걸러 합성한 임시 사운드).

※ 지금은 Mixkit 음원으로 바뀌었다 (PrepareHazardSounds.py → ImportHazardSounds.py, SOUND_LICENSES.md).
  이 스크립트를 다시 실행하면 진짜 음원을 임시 합성음으로 덮어쓰니 실행하지 말 것.

- SW_SOWindLoop      : 기본 바람 (8초 끊김 없는 반복)
- SW_SOGustRise      : 돌풍 경고 (2.2초, 점점 커지며 높아지는 휘파람)
- SW_SOGustBlow      : 돌풍 (3.4초)
- SW_SOWaveApproach  : 파도 경고 (5.2초, 낮게 울리며 다가오는 소리)
- SW_SOWaveCrash     : 파도가 부딪힘 (3초)

실행 (에디터를 닫고):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Audio/BuildHazardSounds.py
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi
WAV 는 Saved/Audio/Hazard 에 만들고 /Game/Stick_On/Audio/Hazard 로 가져온다 (같은 이름은 덮어씀).
"""
import math
import os
import random
import struct
import wave

import unreal

RATE = 32000
DEST = '/Game/Stick_On/Audio/Hazard'
OUT_DIR = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), 'Audio', 'Hazard')
TAU = 2 * math.pi
log = []


def say(m):
    log.append(str(m))
    unreal.log('[HazardSounds] ' + str(m))


def lp_coef(fc):
    return 1.0 - math.exp(-TAU * fc / RATE)


class LP:
    """1차 저역 통과"""
    def __init__(self):
        self.y = 0.0

    def __call__(self, x, fc):
        self.y += lp_coef(fc) * (x - self.y)
        return self.y


class BP:
    """상태 변수 필터 대역 통과 (damp 작을수록 뾰족)"""
    def __init__(self, damp):
        self.low = self.band = 0.0
        self.damp = damp

    def __call__(self, x, fc):
        f = 2.0 * math.sin(math.pi * min(fc, RATE / 6) / RATE)
        high = x - self.low - self.damp * self.band
        self.band += f * high
        self.low += f * self.band
        return self.band


def noise():
    return random.random() * 2.0 - 1.0


def normalize(s, peak):
    m = max(1e-6, max(abs(v) for v in s))
    return [v * peak / m for v in s]


def fade(s, fin=0.01, fout=0.05):
    n = len(s)
    a, b = int(fin * RATE), int(fout * RATE)
    for i in range(a):
        s[i] *= i / a
    for i in range(b):
        s[n - 1 - i] *= i / b
    return s


def write(name, s):
    os.makedirs(OUT_DIR, exist_ok=True)
    path = os.path.join(OUT_DIR, name + '.wav')
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', int(max(-1.0, min(1.0, v)) * 32767)) for v in s))
    return path


# ------------------------------------------------------------------ 소리별 합성
def wind_loop(seconds=8.0, xfade=1.0):
    n, nx = int(seconds * RATE), int(xfade * RATE)
    lo, lo2, mid, whis = LP(), LP(), BP(0.9), BP(0.06)
    out = []
    for i in range(n + nx):
        t = i / RATE
        x = noise()
        # 루프 길이(8초)에 딱 맞는 주기만 써서 이어 붙일 때 흐름이 안 끊긴다
        env = 0.62 + 0.22 * math.sin(TAU * 0.125 * t) + 0.12 * math.sin(TAU * 0.375 * t + 1.0)
        body = lo2(lo(x, 420), 420) * 2.2
        swirl = mid(x, 650 + 260 * math.sin(TAU * 0.25 * t) + 120 * math.sin(TAU * 0.625 * t)) * 0.55
        w = whis(x, 1150 + 180 * math.sin(TAU * 0.125 * t + 2.0)) * 0.10 * (0.5 + 0.5 * math.sin(TAU * 0.25 * t + 0.5))
        out.append((body + swirl + w) * env)
    s = out[:n]
    for i in range(nx):  # 끝 1초를 앞 1초에 겹쳐 이음매를 지운다
        a = i / nx
        s[i] = s[i] * a + out[n + i] * (1 - a)
    return normalize(s, 0.6)


def gust_rise(seconds=2.2):
    n = int(seconds * RATE)
    band, whis, lo = BP(0.8), BP(0.05), LP()
    s = []
    for i in range(n):
        t = i / RATE
        k = t / seconds
        x = noise()
        v = band(x, 300 + 1100 * k * k) * (0.15 + 0.85 * k ** 1.6)
        v += whis(x, 700 + 900 * k) * 0.12 * k
        v += lo(x, 250) * 1.2 * k
        s.append(v)
    return fade(normalize(s, 0.75), 0.02, 0.15)


def gust_blow(seconds=3.4):
    n = int(seconds * RATE)
    lo, band, whis = LP(), BP(0.7), BP(0.05)
    s = []
    for i in range(n):
        t = i / RATE
        env = min(1.0, t / 0.25) * (1.0 if t < seconds - 1.0 else max(0.0, (seconds - t) / 1.0))
        flutter = 0.75 + 0.25 * math.sin(TAU * 6.5 * t) * math.sin(TAU * 0.9 * t)
        x = noise()
        v = lo(x, 900) * 1.6 + band(x, 850 + 400 * math.sin(TAU * 0.7 * t)) * 0.8 + whis(x, 1500) * 0.08
        s.append(v * env * flutter)
    return fade(normalize(s, 0.85), 0.005, 0.1)


def wave_approach(seconds=5.2):
    n = int(seconds * RATE)
    l1, l2, hiss_lo = LP(), LP(), LP()
    s = []
    for i in range(n):
        t = i / RATE
        k = t / seconds
        x = noise()
        rumble = l2(l1(x, 140), 140) * 6.0 * (0.2 + 0.8 * k ** 1.5)
        hiss = (x - hiss_lo(x, 1800)) * 0.25 * k ** 3  # 마지막에 물 쏠리는 쉬익
        s.append(rumble * (0.85 + 0.15 * math.sin(TAU * 1.7 * t)) + hiss)
    return fade(normalize(s, 0.8), 0.3, 0.08)


def wave_crash(seconds=3.0):
    n = int(seconds * RATE)
    body_lo, hiss_lo, l2 = LP(), LP(), LP()
    s = []
    crackle = 0.0
    for i in range(n):
        t = i / RATE
        x = noise()
        atk = min(1.0, t / 0.03)
        body = l2(body_lo(x, 700), 900) * 2.5 * math.exp(-t / 0.7)
        thump = math.sin(TAU * 52 * t) * math.exp(-t / 0.22) * 0.9
        hiss = (x - hiss_lo(x, 2500)) * 0.55 * math.exp(-t / 1.3)
        if random.random() < 0.0025 * math.exp(-t / 1.0):
            crackle = 1.0
        crackle *= 0.97
        s.append((body + thump + hiss + x * crackle * 0.3) * atk)
    return fade(normalize(s, 0.9), 0.003, 0.3)


SOUNDS = [('SW_SOWindLoop', wind_loop, True), ('SW_SOGustRise', gust_rise, False), ('SW_SOGustBlow', gust_blow, False),
          ('SW_SOWaveApproach', wave_approach, False), ('SW_SOWaveCrash', wave_crash, False)]

random.seed(4)
tasks = []
for name, fn, _ in SOUNDS:
    path = write(name, fn())
    t = unreal.AssetImportTask()
    t.set_editor_property('filename', path)
    t.set_editor_property('destination_path', DEST)
    t.set_editor_property('destination_name', name)
    t.set_editor_property('replace_existing', True)
    t.set_editor_property('automated', True)
    t.set_editor_property('save', True)
    tasks.append(t)
    say('wav ' + path)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
for name, _, looping in SOUNDS:
    sw = unreal.load_asset(DEST + '/' + name)
    if not sw:
        say('import failed ' + name)
        continue
    sw.set_editor_property('looping', looping)
    unreal.EditorAssetLibrary.save_loaded_asset(sw, only_if_is_dirty=False)
    say('%s duration=%.2f looping=%s' % (name, sw.get_editor_property('duration'), looping))

with open(unreal.Paths.project_saved_dir() + 'BuildHazardSounds_log.txt', 'w', encoding='utf-8') as fh:
    fh.write('\n'.join(log))
