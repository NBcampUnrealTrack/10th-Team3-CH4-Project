"""시네마틱 카메라 -> 피사체 시선이 맵 지형(StaticMeshActor·판자 바운딩 박스)에 가리는지 검사.

BuildCinematicSequences.py 를 CINE_SHOTS=<json> 으로 실행해 카메라 키 목록을 만든 뒤:
  $env:CINE_SHOTS='<같은 json>'; $env:CINE_LOG='<결과 txt>'
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Cinematics/CheckCameraOcclusion.py ...
바운딩 박스 기준이라 회전한 물체는 실제보다 크게 잡힌다(과잉 경고 가능).
"""
import json
import os
import unreal

MAP = '/Game/Stick_On/Maps/L_ClimbGraybox'
IGNORE = ('SkySphere', 'Seabed')
NEAR_TARGET = 80.0


def seg_box(p, q, lo, hi):
    t0, t1 = 0.0, 1.0
    for i in range(3):
        d = q[i] - p[i]
        if abs(d) < 1e-6:
            if p[i] < lo[i] or p[i] > hi[i]:
                return None
            continue
        a, b = (lo[i] - p[i]) / d, (hi[i] - p[i]) / d
        if a > b:
            a, b = b, a
        t0, t1 = max(t0, a), min(t1, b)
        if t0 > t1:
            return None
    return t0


shots = json.load(open(os.environ['CINE_SHOTS'], encoding='utf-8'))
world = unreal.EditorLoadingAndSavingUtils.load_map(MAP)
boxes = []
for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
    label = a.get_actor_label()
    if any(k in label for k in IGNORE):
        continue
    if not (isinstance(a, unreal.StaticMeshActor) or 'Plank' in a.get_class().get_name()):
        continue
    o, e = a.get_actor_bounds(False)
    boxes.append((label, (o.x - e.x, o.y - e.y, o.z - e.z), (o.x + e.x, o.y + e.y, o.z + e.z)))

out = []
bad = 0
for s in shots:
    p, tg = s['pos'], s['target']
    d = [tg[i] - p[i] for i in range(3)]
    L = sum(v * v for v in d) ** 0.5
    q = [p[i] + d[i] * max(0.0, (L - NEAR_TARGET) / L) for i in range(3)]
    inside = [b[0] for b in boxes if all(b[1][i] <= p[i] <= b[2][i] for i in range(3))]
    hits = [b[0] for b in boxes if seg_box(p, q, b[1], b[2]) is not None]
    status = 'OK'
    if inside or hits:
        status = 'BLOCKED'
        bad += 1
    out.append('%-9s %-16s t=%5.1f %s %s%s' % (s['seq'], s['cam'], s['t'], status,
                                             ('inside:' + ','.join(inside) + ' ') if inside else '',
                                             ('hits:' + ','.join(hits)) if hits else ''))
out.append('blocked keys: %d / %d' % (bad, len(shots)))
open(os.environ['CINE_LOG'], 'w', encoding='utf-8').write('\n'.join(out))
