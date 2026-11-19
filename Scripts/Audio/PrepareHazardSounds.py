"""받아 온 바람·돌풍·파도 음원을 게임에 넣을 수 있게 다듬는다 (언리얼 없이 일반 파이썬으로 실행).

입력 폴더 구조 (CH4_priority_sfx.zip 을 푼 그대로):
  <입력>/SW_SOWindLoop/*.wav, <입력>/SW_SOGustRise/*.wav, ...  (슬롯 폴더마다 첫 wav 를 쓴다)

하는 일:
  - 24bit/확장 형식 wav 를 16bit PCM 으로 바꾼다 (44.1kHz 스테레오 유지).
  - 바람 반복음: 3번 이어 붙인 청음본에서 한 바퀴(앞 1/3)만 잘라 반복 재생용으로 쓴다.
  - 한 번 재생하는 소리: 앞뒤를 짧게 페이드해 딸깍 소리를 없앤다.
  - 음량: 이전 임시 합성음과 같은 RMS 로 맞춘다 (코드의 재생 음량 값을 그대로 쓰기 위해). 피크는 -1dB 를 넘지 않는다.

실행:
  python -I Scripts/Audio/PrepareHazardSounds.py <입력 폴더> CH4/Saved/Audio/HazardReal
그다음 ImportHazardSounds.py 로 언리얼에 가져온다.
"""
import array
import glob
import math
import os
import struct
import sys

# 슬롯: (목표 RMS dB, 반복 여부)
SLOTS = {
    'SW_SOWindLoop': (-18.9, True),
    'SW_SOGustRise': (-19.8, False),
    'SW_SOGustBlow': (-15.0, False),
    'SW_SOWaveApproach': (-19.5, False),
    'SW_SOWaveCrash': (-19.7, False),
}
PEAK_LIMIT_DB = -1.0


def load(path):
    d = open(path, 'rb').read()
    if d[:4] != b'RIFF' or d[8:12] != b'WAVE':
        raise ValueError('not a wav: ' + path)
    i, fmt, data = 12, None, None
    while i + 8 <= len(d):
        cid = d[i:i + 4]
        size = struct.unpack('<I', d[i + 4:i + 8])[0]
        body = d[i + 8:i + 8 + size]
        if cid == b'fmt ':
            fmt = body
        elif cid == b'data':
            data = body
        i += 8 + size + (size & 1)
    tag, ch, rate, _, _, bits = struct.unpack('<HHIIHH', fmt[:16])
    if tag == 0xFFFE:
        tag = struct.unpack('<H', fmt[24:26])[0]
    if tag == 3 and bits == 32:
        s = array.array('f')
        s.frombytes(data)
        s = list(s)
    elif tag == 1 and bits == 16:
        s = array.array('h')
        s.frombytes(data)
        s = [x / 32768 for x in s]
    elif tag == 1 and bits == 24:
        s = [int.from_bytes(data[k:k + 3], 'little', signed=True) / 8388608 for k in range(0, len(data) - 2, 3)]
    else:
        raise ValueError('unsupported format %d/%dbit: %s' % (tag, bits, path))
    return rate, [s[c::ch] for c in range(ch)]


def save(path, rate, chans):
    ch, n = len(chans), len(chans[0])
    a = array.array('h')
    for k in range(n):
        for c in range(ch):
            a.append(max(-32767, min(32767, int(round(chans[c][k] * 32767)))))
    b = a.tobytes()
    hdr = (b'RIFF' + struct.pack('<I', 36 + len(b)) + b'WAVEfmt ' +
           struct.pack('<IHHIIHH', 16, 1, ch, rate, rate * ch * 2, ch * 2, 16) + b'data' + struct.pack('<I', len(b)))
    with open(path, 'wb') as f:
        f.write(hdr + b)


def db(x):
    return 20 * math.log10(x + 1e-12)


def stats(chans):
    flat = [x for c in chans for x in c]
    return max(abs(x) for x in flat), math.sqrt(sum(x * x for x in flat) / len(flat))


def fade(chans, rate, fin, fout):
    n = len(chans[0])
    a, b = int(fin * rate), int(fout * rate)
    for c in chans:
        for k in range(a):
            c[k] *= k / a
        for k in range(b):
            c[n - 1 - k] *= k / b


def main(src, dst):
    os.makedirs(dst, exist_ok=True)
    for slot, (target_rms, looping) in SLOTS.items():
        files = sorted(glob.glob(os.path.join(src, slot, '*.wav')))
        if not files:
            print('%-18s 없음 (건너뜀)' % slot)
            continue
        rate, chans = load(files[0])
        if looping:
            # 청음본은 같은 루프를 3번 이어 붙인 것 → 한 바퀴만 남긴다
            n = len(chans[0]) // 3
            chans = [c[:n] for c in chans]
            seam = max(abs(c[-1] - c[0]) for c in chans)
            print('%-18s 반복 지점 차이 %.4f' % (slot, seam))
        else:
            fade(chans, rate, 0.005, 0.08)
        peak, rms = stats(chans)
        gain_db = min(target_rms - db(rms), PEAK_LIMIT_DB - db(peak))
        g = 10 ** (gain_db / 20)
        chans = [[x * g for x in c] for c in chans]
        peak, rms = stats(chans)
        out = os.path.join(dst, slot + '.wav')
        save(out, rate, chans)
        print('%-18s %s  %.2f초  %+.1fdB → 피크 %.1f RMS %.1f' % (slot, os.path.basename(files[0]), len(chans[0]) / rate,
                                                              gain_db, db(peak), db(rms)))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
