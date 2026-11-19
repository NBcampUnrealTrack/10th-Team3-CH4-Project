"""BenchHazardFX.sh 가 남긴 CSV 를 조건별로 정리한다 (일반 파이썬, 언리얼 불필요).

사용: <엔진 python.exe> -I Scripts/FX/AnalyzeBench.py [csv 경로, 생략하면 CH4/Saved/Profiling/CSV 의 최신 파일]
- 각 300프레임 구간의 앞 60프레임은 전환 직후라 버린다.
- 전체 앞 20% 는 로딩·셰이더 컴파일 영향이 있어 버린다.
- 조건마다 평균과 상위 1% (느린 프레임) ms 를 낸다.
"""
import csv
import glob
import os
import statistics
import sys

SWITCH = 300
SETTLE = 60
NAMES = {0: '0 연출 없음', 1: '1 수정 전 (매 프레임 재생성)', 2: '2 수정 후'}
COLUMNS = ['FrameTime', 'GameThreadTime', 'RenderThreadTime', 'RHIThreadTime', 'GPUTime']


def latest_csv():
    root = os.path.join(os.path.dirname(__file__), '..', '..', 'CH4', 'Saved', 'Profiling', 'CSV')
    files = sorted(glob.glob(os.path.join(root, '*.csv')), key=os.path.getmtime)
    if not files:
        sys.exit('CSV 가 없습니다: ' + root)
    return files[-1]


def p99(values):
    s = sorted(values)
    return s[min(len(s) - 1, int(len(s) * 0.99))]


path = sys.argv[1] if len(sys.argv) > 1 else latest_csv()
with open(path, newline='', encoding='utf-8', errors='replace') as fh:
    rows = list(csv.reader(fh))
header = rows[0]
idx = {name: i for i, name in enumerate(header)}


def is_frame(r):
    # 첫 열(EVENTS)은 대부분 비어 있고, 파일 끝에는 메타데이터 줄이 붙는다
    try:
        float(r[idx['FrameTime']])
        return True
    except (KeyError, ValueError, IndexError):
        return False


data = [r for r in rows[1:] if is_frame(r)]
mode_col = idx.get('SOHazardFX/BenchMode')
streak_col = idx.get('SOHazardFX/ActiveStreaks')
bits_col = idx.get('SOHazardFX/ActiveBits')
if mode_col is None:
    sys.exit('A/B 조건 열을 찾지 못했습니다. 열 목록: ' + ', '.join(header[:40]))
cols = [c for c in COLUMNS if c in idx]

skip = len(data) // 5
groups = {}
for n, r in enumerate(data):
    if n < skip or n % SWITCH < SETTLE:
        continue
    try:
        key = int(float(r[mode_col]))
        extra = [float(r[streak_col]) if streak_col is not None else 0.0, float(r[bits_col]) if bits_col is not None else 0.0]
        groups.setdefault(key, []).append([float(r[idx[c]]) for c in cols] + extra)
    except (ValueError, IndexError):
        continue

print('파일:', path)
print('전체 프레임 %d, 분석에 쓴 프레임 %d' % (len(data), sum(len(v) for v in groups.values())))
base = None
for key in [0, 1, 2]:
    frames = groups.get(key, [])
    if not frames:
        print(NAMES[key], ': 데이터 없음')
        continue
    line = []
    means = {}
    for i, c in enumerate(cols):
        vals = [f[i] for f in frames]
        means[c] = statistics.mean(vals)
        line.append('%s 평균 %.2f / 상위1%% %.2f' % (c, means[c], p99(vals)))
    if key != 0:
        line.append('화면 조각 평균: 리본 %.0f개, 먼지·종이·물보라 %.0f개' % (statistics.mean(f[-2] for f in frames), statistics.mean(f[-1] for f in frames)))
    if key == 0:
        base = means
    print('\n[%s] %d 프레임' % (NAMES[key], len(frames)))
    for s in line:
        print('  ' + s)
    if base and key != 0:
        print('  연출 비용(기준 대비): ' + ', '.join('%s +%.2fms' % (c, means[c] - base[c]) for c in cols))
