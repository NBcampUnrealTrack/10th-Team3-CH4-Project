"""인트로/탈출 시네마틱 Level Sequence 생성 (L_StickOnCity 좌표 기준).

실행 (에디터를 닫은 상태):
  & 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/CH4/CH4.uproject" `
    -run=pythonscript "-script=$PWD/Scripts/Cinematics/BuildCinematicSequences.py" `
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

- 맵은 수정하지 않는다. 모든 배우/카메라/소품은 시퀀스의 Spawnable 이다.
- 이미 있는 시퀀스는 건드리지 않는다. 다시 만들려면 $env:CINE_REBUILD='1' (손으로 고친 내용은 사라진다).
- 인트로: 물 빠진 도시. 출발 건물 앞 큰길에서 일하던 인부들이 서쪽 해안(물이 빠져 드러난 바닥) 너머의 쓰나미를 보고 건물로 뛰어 들어가고,
  옥상(11m) 계단실 문을 열고 나와 PlayerStart 자리에 선다 (계단실은 시퀀스 안에서만 있는 소품). 길거리 장면 동안은 맵의 바다(Ocean, WaterZone)를 숨긴다.
- 탈출: 목표 T2 옥상(98.3m)에서 조명탄을 들고, 헬기가 바다(+X) 쪽에서 온다.
"""
import math
import os
import sys
import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import flare_trail as FT  # noqa: E402

MAP_PATH = '/Game/Stick_On/Maps/L_StickOnCity'

# L_StickOnCity 기준 좌표 (cm). 바다는 서쪽 해안(안벽 x -75m) 너머와 동쪽 고층 지대 너머, 기본 수면 Z=600
STREET_Z = 0.0                     # 도시 바닥 (CityBase). 물이 빠진 인트로 길거리 장면
START_ROOF_Z = 1100.0              # Z1 출발 옥상 바닥 (옥상 x -750..450, y 800..2000)
START_A, START_B = (-250, 1400), (0, 1400)  # PlayerStart_0 / _1
GOAL_FLARE = (9760, 2000)          # RooftopFlare (T2 옥상 x 9000..11000, y 1000..3000)
GOAL_ROOF_Z = 9830.0
SEA_Z = 600.0

SEQ_DIR = '/Game/Stick_On/Cinematics/Sequences'
ANIM = '/Game/Stick_On/Cinematics/Animations/'
FPS = 30
REBUILD = os.environ.get('CINE_REBUILD') == '1'

WORKER_MESH = '/Game/StylizedArmyPackA/Soldiers_Animations/SK_Base_A_pose_france'
IDLE = '/Game/StylizedArmyPackA/Soldiers_Animations/Idle'
HELI_MESH = '/Game/Fab/Low_Poly_Helicopter/low_poly_helicopter/SkeletalMeshes/low_poly_helicopter'
HELI_ANIM = '/Game/Fab/Low_Poly_Helicopter/low_poly_helicopter/SkeletalMeshes/low_poly_helicopter_Anim'
FLARE_MESH = '/Game/Fab/Handheld_Flare/the_flare/StaticMeshes/the_flare'
FLARE_FX_BP = '/Game/Stick_On/Cinematics/FX/BP_SOFlareHandFire'  # 연기 없는 불꽃 (연기는 Flare_Smoke 가 월드에서)
# the_flare 메시(로컬 단위)의 두 끝. 길이 약 15.5cm 로 대각선으로 누워 있다.
# 맵 옥상 조명탄(4배)과 같은 크기로 손에 들고, 둥근 끝(CAP)에서 불꽃·연기가 나온다
FLARE_CAP = (-5.3, 1.69, 4.85)
FLARE_BASE = (5.71, -1.39, -5.66)
FLARE_SCALE = 4.0
FLARE_GRIP = 0.25  # 바닥 끝에서 25% 지점을 손에 쥔다
SMOKE_MESH = '/Game/Stick_On/Cinematics/FX/SM_SOFlareSmokePuffs'
SHOVEL_MESH = '/Game/Stick_On/Cinematics/Props/SM_SOShovel'  # Scripts/Props/BuildProps.py (손잡이 끝 원점, 자루 -Z)
SHOVEL_TOP_GRIP = 8.0  # 위 손(오른손)이 쥐는 곳: 손잡이 끝에서 자루를 따라 8cm
TRAIL_SMOKE_MAT = '/Game/Stick_On/Cinematics/FX/M_SOFlareTrailSmoke'  # BuildFlareFX.py
ROOFTOP_FLARE_LABEL = 'RooftopFlare'  # 맵에 놓인 조명탄. 인부가 집어 든 것으로 보이도록 시퀀스 동안 숨긴다
CUBE = '/Engine/BasicShapes/Cube'
SPHERE = '/Engine/BasicShapes/Sphere'
CON = '/Game/Construction_VOL1/Meshes/'

# 플레이어 BP 의 메시가 -90 yaw 로 붙어 있으므로 같은 보정을 준다
MESH_YAW = -90.0
HELI_YAW = 0.0  # Fab 헬기 기수가 로컬 -X. 바다(+X)에서 도시(-X) 쪽으로 날 때 0

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
SX = unreal.MovieSceneSequenceExtensions
CONST = unreal.MovieSceneKeyInterpolation.CONSTANT
AUTO = unreal.MovieSceneKeyInterpolation.AUTO
LINEAR = unreal.MovieSceneKeyInterpolation.LINEAR
log = []
SHOTS = []  # 카메라 키마다 (위치, 바라보는 대상) - 가림 검사용


def say(msg):
    log.append(msg)
    unreal.log('[CineBuild] ' + msg)


def f(sec):
    return unreal.FrameNumber(int(round(sec * FPS)))


def load(path):
    a = unreal.load_asset(path)
    if not a:
        raise RuntimeError('missing asset ' + path)
    return a


def new_sequence(name, seconds):
    path = SEQ_DIR + '/' + name
    if eal.does_asset_exist(path):
        if not REBUILD:
            say('skip existing ' + path)
            return None
        eal.delete_asset(path)
    seq = tools.create_asset(name, SEQ_DIR, unreal.LevelSequence, unreal.LevelSequenceFactoryNew())
    SX.set_display_rate(seq, unreal.FrameRate(FPS, 1))
    SX.set_playback_start(seq, 0)
    SX.set_playback_end(seq, int(seconds * FPS))
    SX.set_view_range_start(seq, -0.5)
    SX.set_view_range_end(seq, seconds + 0.5)
    return seq


def ensure_spawn_track(seq, binding, seconds):
    if binding.find_tracks_by_exact_type(unreal.MovieSceneSpawnTrack):
        return
    tr = binding.add_track(unreal.MovieSceneSpawnTrack)
    sec = tr.add_section()
    sec.set_range(0, f(seconds).value)
    sec.get_all_channels()[0].set_default(True)


def spawnable(seq, cls, label, seconds):
    b = SX.add_spawnable_from_class(seq, cls)
    b.set_display_name(label)
    ensure_spawn_track(seq, b, seconds)
    return b, b.get_object_template()


def skel_actor(seq, label, mesh, seconds):
    b, t = spawnable(seq, unreal.SkeletalMeshActor, label, seconds)
    comp = t.get_editor_property('skeletal_mesh_component')
    try:
        comp.set_skeletal_mesh_asset(mesh)
    except AttributeError:
        comp.set_editor_property('skeletal_mesh', mesh)
    comp.set_editor_property('animation_mode', unreal.AnimationMode.ANIMATION_SINGLE_NODE)
    return b


def static_actor(seq, label, mesh, seconds):
    b, t = spawnable(seq, unreal.StaticMeshActor, label, seconds)
    comp = t.get_editor_property('static_mesh_component')
    comp.set_editor_property('mobility', unreal.ComponentMobility.MOVABLE)
    comp.set_static_mesh(mesh)
    return b


def transform(binding, seconds, keys, scale=(1, 1, 1)):
    """keys: [(sec, (x,y,z), yaw[, pitch[, interp[, roll]]])]"""
    tr = binding.add_track(unreal.MovieScene3DTransformTrack)
    sec = tr.add_section()
    sec.set_range(0, f(seconds).value)
    ch = sec.get_all_channels()
    for k in keys:
        t, loc, yaw = k[0], k[1], k[2]
        pitch = k[3] if len(k) > 3 else 0.0
        interp = k[4] if len(k) > 4 else AUTO
        roll = k[5] if len(k) > 5 else 0.0
        fr = f(t)
        for i, v in enumerate(loc):
            ch[i].add_key(fr, float(v), interpolation=interp)
        ch[3].add_key(fr, float(roll), interpolation=interp)
        ch[4].add_key(fr, float(pitch), interpolation=interp)
        ch[5].add_key(fr, float(yaw), interpolation=interp)
    for i, v in enumerate(scale):
        ch[6 + i].set_default(float(v))
    return sec


def actor_keys(keys):
    """배우 yaw(바라보는 방향)를 메시 yaw 로 바꾼다."""
    return [(k[0], k[1], k[2] + MESH_YAW) + tuple(k[3:]) for k in keys]


def anims(seq, binding, clips, blend=0.35, layers=()):
    """clips: [(asset, start_sec, end_sec[, {'rate':, 'weight':}])]
    이웃한 클립은 blend 초만큼 겹치고 ease in/out 으로 크로스페이드한다 (행을 번갈아 배치).
    layers: [(asset, start, end, weight)] 같은 시간에 섞어 넣는 보조 클립 (예: 동작을 약하게)."""
    tick = SX.get_tick_resolution(seq)
    ticks = lambda s: int(round(s * tick.numerator / tick.denominator))
    tr = binding.add_track(unreal.MovieSceneSkeletalAnimationTrack)

    def add(asset, s, e, row, ease_in, ease_out, rate=1.0, weight=1.0):
        sec = tr.add_section()
        sec.set_range(f(s).value, f(e).value)
        p = sec.get_editor_property('params')
        p.set_editor_property('animation', load(asset))
        if rate != 1.0:
            p.set_editor_property('play_rate', unreal.MovieSceneTimeWarpVariant(rate))
        sec.set_editor_property('params', p)
        sec.set_row_index(row)
        if ease_in:
            sec.set_ease_in_duration(ticks(ease_in))
        if ease_out:
            sec.set_ease_out_duration(ticks(ease_out))
        if weight != 1.0:
            for ch in sec.get_all_channels():
                if 'Weight' in str(ch.channel_name):
                    ch.set_default(weight)

    last = len(clips) - 1
    for i, c in enumerate(clips):
        opt = c[3] if len(c) > 3 else {}
        s = c[1] - (blend / 2 if i > 0 else 0)
        e = c[2] + (blend / 2 if i < last else 0)
        add(c[0], s, e, i % 2, blend if i > 0 else 0, blend if i < last else 0,
            opt.get('rate', 1.0), opt.get('weight', 1.0))
    for asset, s, e, w in layers:
        add(asset, s, e, 2, 0, 0, 1.0, w)


def look(cam, target):
    r = unreal.MathLibrary.find_look_at_rotation(unreal.Vector(*cam), unreal.Vector(*target))
    return r.yaw, r.pitch


def camera(seq, label, seconds, shots, focus=None, aperture=5.6):
    """shots: [(sec, cam_pos, look_target)] -> 카메라 하나, 위치/시선 키
    초점: 기본은 첫 키의 카메라~바라보는 대상 거리 (4차 리뷰: 기본 초점이 먼 곳이라 인물이 흐렸음)"""
    b, t = spawnable(seq, unreal.CineCameraActor, label, seconds)
    cc = t.get_editor_property('camera_component')
    fs = cc.get_editor_property('focus_settings')
    fs.set_editor_property('focus_method', unreal.CameraFocusMethod.MANUAL)
    d = focus or unreal.Vector(*shots[0][1]).distance(unreal.Vector(*shots[0][2]))
    fs.set_editor_property('manual_focus_distance', float(d))
    cc.set_editor_property('focus_settings', fs)
    cc.set_editor_property('current_aperture', float(aperture))
    keys = []
    for s, pos, tgt in shots:
        yaw, pitch = look(pos, tgt)
        keys.append((s, pos, yaw, pitch))
        SHOTS.append({'seq': SX.get_name(seq) if hasattr(SX, 'get_name') else seq.get_name(), 'cam': label,
                      't': s, 'pos': list(pos), 'target': list(tgt)})
    transform(b, seconds, keys)
    return b


def cut_track(seq, cuts):
    """cuts: [(binding, start, end)]"""
    tr = SX.add_track(seq, unreal.MovieSceneCameraCutTrack)
    for b, s, e in cuts:
        sec = tr.add_section()
        sec.set_range(f(s).value, f(e).value)
        sec.set_camera_binding_id(SX.get_binding_id(seq, b))


def fade(seq, seconds, keys):
    tr = SX.add_track(seq, unreal.MovieSceneFadeTrack)
    sec = tr.add_section()
    sec.set_range(0, f(seconds).value)
    ch = sec.get_all_channels()[0]
    for t, v in keys:
        ch.add_key(f(t), float(v))


_CHAINS = {}


def bone_chain(mesh, bone):
    key = (mesh.get_path_name(), bone)
    if key not in _CHAINS:
        mod = unreal.SkeletonModifier()
        mod.set_skeletal_mesh(mesh)
        chain = []
        b = bone
        while b and str(b) != 'None':
            chain.append(str(b))
            b = mod.get_parent_name(b)
        _CHAINS[key] = chain
    return _CHAINS[key]


def bone_cs(mesh, anim, bone, t):
    """애니메이션 t 초에서 bone 의 컴포넌트 공간 트랜스폼"""
    xf = unreal.Transform()
    for name in reversed(bone_chain(mesh, bone)):
        xf = unreal.AnimationLibrary.get_bone_pose_for_time(anim, name, t, False).multiply(xf)
    return xf


def blended_cs(mesh, weighted, bone):
    """여러 클립을 가중치로 섞은 포즈(시퀀서처럼 뼈마다 로컬 공간에서 섞고 합을 1로)에서 bone 의 컴포넌트 공간 트랜스폼.
    weighted: [(anim, 애니 시간, 가중치)]"""
    total = sum(w for _, _, w in weighted) or 1.0
    xf = unreal.Transform()
    for name in reversed(bone_chain(mesh, bone)):
        loc, q0, acc = [0.0, 0.0, 0.0], None, [0.0, 0.0, 0.0, 0.0]
        for an, t, w in weighted:
            lx = unreal.AnimationLibrary.get_bone_pose_for_time(an, name, t, False)
            w /= total
            v = lx.translation
            loc = [loc[0] + v.x * w, loc[1] + v.y * w, loc[2] + v.z * w]
            q = lx.rotation
            qv = [q.x, q.y, q.z, q.w]
            if q0 is None:
                q0 = qv
            elif sum(a * b for a, b in zip(q0, qv)) < 0:
                qv = [-c for c in qv]
            acc = [acc[i] + qv[i] * w for i in range(4)]
        n = sum(c * c for c in acc) ** 0.5 or 1.0
        local = unreal.Transform(location=unreal.Vector(*loc),
                                 rotation=unreal.Quat(acc[0] / n, acc[1] / n, acc[2] / n, acc[3] / n).rotator())
        xf = local.multiply(xf)
    return xf


def rot_between(a, b):
    """방향 a 를 b 로 돌리는 Quat"""
    a = unreal.Vector(*a).normal()
    b = unreal.Vector(*b).normal()
    d = max(-1.0, min(1.0, a.dot(b)))
    ax = a.cross(b)
    if ax.length() < 1e-6:
        ax = unreal.Vector(0, 0, 1) if abs(a.z) < 0.9 else unreal.Vector(1, 0, 0)
    ax = ax.normal()
    h = math.acos(d) / 2
    return unreal.Quat(ax.x * math.sin(h), ax.y * math.sin(h), ax.z * math.sin(h), math.cos(h))


# hand_l 뼈 공간에서 주먹 속(쥔 막대가 지나가는 곳). 손가락은 뼈의 -Y 로 뻗고(첫 마디 약 -11cm),
# 손바닥 쪽은 -Z(엄지 쪽), 검지 쪽이 +X. 뼈 원점은 손목이라 그대로 붙이면 조명탄이 주먹 옆에 떠 보인다
PALM_GRIP = (0.9, -10.0, -3.0)


def flare_grip(worker_mesh, raise_anim):
    """주먹 속(PALM_GRIP)을 조명탄 손잡이(바닥에서 FLARE_GRIP 지점)가 지나가도록 하는 소켓(hand_l) 기준 위치·회전.
    막대는 주먹을 가로지르는 방향(손 X 축)으로 쥐고, 들어 올린 순간 위를 향하는 쪽(검지·엄지 쪽)으로 둥근 끝이 나온다"""
    L = unreal.AnimationLibrary.get_sequence_length(raise_anim)
    best = max((bone_cs(worker_mesh, raise_anim, 'hand_l', L * i / 40) for i in range(41)), key=lambda x: x.translation.z)
    up_in_hand = best.rotation.unrotate_vector(unreal.Vector(0, 0, 1))
    across = (1.0, 0.0, 0.0) if up_in_hand.x >= 0 else (-1.0, 0.0, 0.0)
    # 주먹 방향과 위쪽을 섞어 조금 세운다 (완전히 가로로 누우면 불꽃이 옆으로 나와 어색하다)
    tilt = [across[i] * 0.75 + (up_in_hand.x, up_in_hand.y, up_in_hand.z)[i] * 0.25 for i in range(3)]
    axis = [FLARE_CAP[i] - FLARE_BASE[i] for i in range(3)]
    q = rot_between(axis, tilt)
    grip = unreal.Vector(*[(FLARE_BASE[i] + (FLARE_CAP[i] - FLARE_BASE[i]) * FLARE_GRIP) * FLARE_SCALE for i in range(3)])
    loc = unreal.Vector(*PALM_GRIP) - q.rotate_vector(grip)
    r = q.rotator()
    say('flare grip: hand peak z=%.0f up_in_hand=%s loc=%s rot=%s' % (best.translation.z, up_in_hand, loc, r))
    return (loc.x, loc.y, loc.z), r


def clip_weights(clips, blend, t):
    """anims() 와 같은 배치에서 t 초에 재생 중인 [(asset, 애니 시간, 가중치)]"""
    smooth = lambda x: x * x * (3 - 2 * x)
    res, last = [], len(clips) - 1
    for i, c in enumerate(clips):
        opt = c[3] if len(c) > 3 else {}
        s = c[1] - (blend / 2 if i > 0 else 0)
        e = c[2] + (blend / 2 if i < last else 0)
        if not (s <= t <= e):
            continue
        w = 1.0
        if i > 0 and t < s + blend:
            w *= smooth((t - s) / blend)
        if i < last and t > e - blend:
            w *= smooth((e - t) / blend)
        res.append((c[0], (t - s) * opt.get('rate', 1.0), w))
    return res


_ANIM_CACHE = {}


def pose_at(clips, layers, t):
    """anims(clips, layers) 배치에서 t 초의 [(anim, 애니 시간(반복 반영), 가중치)]"""
    res = []
    items = clip_weights(clips, 0.35, t) + [(a, t - s, w) for a, s, e, w in layers if s <= t <= e]
    for asset, at, w in items:
        if asset not in _ANIM_CACHE:
            an = load(asset)
            _ANIM_CACHE[asset] = (an, unreal.AnimationLibrary.get_sequence_length(an))
        an, L = _ANIM_CACHE[asset]
        res.append((an, at % L if at > L else at, w))
    return res


def unwind(prev, v):
    while v - prev > 180:
        v -= 360
    while v - prev < -180:
        v += 360
    return v


def shovel_keys(worker, clips, layers, t0, t1, fps=30):
    """두 손 모두 자루에 닿게 하는, 오른손(hand_r) 기준 삽 트랜스폼 키.
    위 손(오른손) 주먹 속을 손잡이 끝에서 SHOVEL_TOP_GRIP 지점에, 자루는 왼손 주먹 속을 향하게 한다.
    날의 면은 인부 앞쪽(컴포넌트 +Y)을 향한다"""
    palm_r = unreal.Vector(-PALM_GRIP[0], PALM_GRIP[1], PALM_GRIP[2])  # 오른손은 왼손을 X 로 뒤집은 뼈 배치
    palm_l = unreal.Vector(*PALM_GRIP)
    keys, prev, gaps = [], None, []
    n = int(round((t1 - t0) * fps))
    for i in range(n + 1):
        t = t0 + (t1 - t0) * i / n
        pose = pose_at(clips, layers, t)
        hr = blended_cs(worker, pose, 'hand_r')
        hl = blended_cs(worker, pose, 'hand_l')
        pr, pl = hr.transform_location(palm_r), hl.transform_location(palm_l)
        gaps.append((pl - pr).length())
        down = (pl - pr).normal()
        fwd = unreal.Vector(0, 1, 0)
        face = (fwd - down * fwd.dot(down)).normal()
        rot = unreal.MathLibrary.make_rot_from_zy(down * -1.0, face)
        loc = pr - rot.quaternion().rotate_vector(unreal.Vector(0, 0, -SHOVEL_TOP_GRIP))
        rel = unreal.Transform(location=loc, rotation=rot).multiply(hr.inverse())
        r, v = rel.rotation.rotator(), rel.translation
        ypr = [r.yaw, r.pitch, r.roll]
        if prev:
            ypr = [unwind(prev[k], ypr[k]) for k in range(3)]
        prev = ypr
        keys.append((t, (v.x, v.y, v.z), ypr[0], ypr[1], LINEAR, ypr[2]))
    say('shovel keys: %d (%.1f~%.1fs) hand gap %.0f~%.0fcm' % (len(keys), t0, t1, min(gaps), max(gaps)))
    return keys


def flare_trail(worker, clips, actor_loc, actor_yaw, grip_loc, grip_rot, seconds):
    """조명탄 둥근 끝의 월드 궤적을 구워 T_SOFlareTrail 에 넣고, 연기 액터를 놓을 기준점을 돌려준다"""
    actor_xf = unreal.Transform(location=unreal.Vector(*actor_loc), rotation=unreal.Rotator(roll=0, pitch=0, yaw=actor_yaw))
    rel = unreal.Transform(location=unreal.Vector(*grip_loc), rotation=grip_rot,
                           scale=unreal.Vector(FLARE_SCALE, FLARE_SCALE, FLARE_SCALE))
    cap = unreal.Vector(*FLARE_CAP)
    cache = {}
    pts = []
    for i in range(FT.TRAIL_SAMPLES):
        t = FT.TRAIL_SECONDS * i / (FT.TRAIL_SAMPLES - 1)
        acc, wsum = [0.0, 0.0, 0.0], 0.0
        for asset, at, w in clip_weights(clips, 0.35, min(t, seconds)):
            if asset not in cache:
                an = load(asset)
                cache[asset] = (an, unreal.AnimationLibrary.get_sequence_length(an))
            an, L = cache[asset]
            hand = bone_cs(worker, an, 'hand_l', at % L if at > L else at)
            p = rel.multiply(hand).multiply(actor_xf).transform_location(cap)
            acc = [acc[0] + p.x * w, acc[1] + p.y * w, acc[2] + p.z * w]
            wsum += w
        pts.append([v / max(wsum, 1e-6) for v in acc])
    lo = [min(p[k] for p in pts) for k in range(3)]
    hi = [max(p[k] for p in pts) for k in range(3)]
    anchor = [(lo[k] + hi[k]) / 2 for k in range(3)]
    half = max((hi[k] - lo[k]) / 2 for k in range(3))
    say('flare trail: lo=%s hi=%s half=%.0f (limit %.0f)' % ([round(v) for v in lo], [round(v) for v in hi], half, FT.TRAIL_RANGE))
    FT.import_trail([[p[k] - anchor[k] for k in range(3)] for p in pts])
    return anchor


def trail_clock(seq, seconds):
    """MPC_SOFlareTrail.SeqTime 을 시퀀스 시간과 같게 (연기 머티리얼의 시계)"""
    tr = SX.add_track(seq, unreal.MovieSceneMaterialParameterCollectionTrack)
    tr.set_editor_property('mpc', FT.ensure_mpc())
    sec = tr.add_section()
    sec.set_range(0, f(seconds).value)
    sec.add_scalar_parameter_key(FT.TRAIL_PARAM, unreal.FrameNumber(0), 0.0)
    chs = sec.get_all_channels()
    for ch in chs:
        for k in ch.get_keys():
            ch.remove_key(k)
        ch.add_key(f(0), 0.0, interpolation=LINEAR)
        ch.add_key(f(seconds), float(seconds), interpolation=LINEAR)
    say('trail clock: %d channel(s) %s' % (len(chs), [str(c.channel_name) for c in chs]))


def hide_level_actor(seq, label, seconds):
    """맵에 놓인 액터를 시퀀스 동안 숨긴다 (possessable + visibility). 맵을 못 찾으면 건너뛴다"""
    try:
        world = unreal.EditorLevelLibrary.get_editor_world()
        actor = next((a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
                      if a.get_actor_label() == label), None)
        if not actor:
            say('hide: %s not found in map' % label)
            return
        b = SX.add_possessable(seq, actor)
        tr = b.add_track(unreal.MovieSceneVisibilityTrack)
        sec = tr.add_section()
        sec.set_range(0, f(seconds).value)
        ch = sec.get_all_channels()[0]
        ch.set_default(False)
        ch.add_key(f(0), False)
        say('hide: %s hidden during sequence' % label)
    except Exception as e:
        say('hide failed (%s)' % e)


def level_visibility(seq, label, seconds, keys):
    """맵에 놓인 액터의 보임/숨김을 시간에 따라 바꾼다. keys: [(sec, bool)]"""
    world = unreal.EditorLevelLibrary.get_editor_world()
    actor = next((a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
                  if a.get_actor_label() == label), None)
    if not actor:
        say('visibility: %s not found in map' % label)
        return
    b = SX.add_possessable(seq, actor)
    tr = b.add_track(unreal.MovieSceneVisibilityTrack)
    sec = tr.add_section()
    sec.set_range(0, f(seconds).value)
    ch = sec.get_all_channels()[0]
    ch.set_default(keys[0][1])
    for t, v in keys:
        ch.add_key(f(t), v)
    say('visibility: %s %s' % (label, keys))


def attach(binding, parent, seq, socket, seconds):
    try:
        tr = binding.add_track(unreal.MovieScene3DAttachTrack)
        sec = tr.add_section()
        sec.set_range(0, f(seconds).value)
        sec.set_constraint_binding_id(SX.get_binding_id(seq, parent))
        sec.set_editor_property('attach_socket_name', socket)
        return True
    except Exception as e:
        say('attach failed (%s) - 조명탄은 손에 직접 붙여야 함' % e)
        return False


# ---------------------------------------------------------------- 인트로
WAVE_MESH = '/Game/Stick_On/Cinematics/Wave/SM_SOTsunamiWave'  # BuildTsunamiWave.py 로 생성
NATIVE_RUN = '/Game/StylizedArmyPackA/Soldiers_Animations/run'


LPLAB = '/Game/LPLab/Mesh/'
ROOF_CEILING = '/Game/Stick_On/Meshes/Parts/Unfinished/SM_Ind_Unf_Ceiling_01'


def build_intro():
    """물이 빠진 도시. 출발 건물(벽돌 상가) 남쪽 큰길에서 건물 벽을 보고 일하던 두 인부가, 서쪽 해안(물이 빠져 드러난 바닥)
    너머에서 솟은 쓰나미를 보고 건물 서쪽 출입문으로 달려간다 -> 파도가 큰길을 덮친다 -> 옥상 계단실 문을 열고 나와
    자리에 선다(물이 찬 도시) -> 인부 뒤에서 목표 T2 타워(98m)를 올려다보고, 그 위로 구조 헬기가 지나간다"""
    T = 24.5
    seq = new_sequence('LS_Intro', T)
    if not seq:
        return
    worker = load(WORKER_MESH)
    G = STREET_Z
    START = 3.5  # 항공 컷은 뺐다 (물 빠진 해안이 통째로 드러나고 맵 밖이 보여서). 재생은 일하는 컷부터
    SX.set_playback_start(seq, int(START * FPS))
    SX.set_view_range_start(seq, START - 0.5)
    ROOF = START_ROOF_Z
    RUN0, TURN = 10.6, 0.5
    DOOR_CUT = 16.0  # 두 인부가 출입문 앞에 닿는 순간 컷 (멈춰 서 있는 프레임 없이)
    FLOOD = 17.5     # 이 시각(옥상 컷)부터 바다(물)가 보인다. 그 전에는 물이 빠진 도시

    # 맵의 바다는 처음부터 6m 차 있으므로, 길거리 장면 동안만 바다를 숨겨 물 빠진 도시(드러난 해안 바닥)로 보이게 한다
    for label in ('Ocean', 'WaterZone'):
        level_visibility(seq, label, T, [(0, False), (FLOOD, True)])

    # 큰길(건물 남쪽 y -700..700, 서쪽 해안까지 막힘 없음)에서 북쪽(+Y, 건물 남쪽 벽)을 보고 일한다
    # -> 오른쪽(-X)이 서쪽 해안. B 는 A 의 왼쪽(동쪽)에 있어 A 가 오른쪽을 볼 때 가리지 않는다
    A0, B0 = (-600, 480, G), (-250, 450, G)
    # 서쪽 모퉁이를 돌아 건물 서쪽 면(x -773)의 상가 출입문(y 1387..1990) 앞까지. 둘이 같은 순간(DOOR_CUT)에 닿는다
    A_PATH = [(RUN0 + TURN, A0, 180), (12.7, (-980, 620, G), 180), (13.0, (-990, 700, G), 90),
              (15.6, (-950, 1440, G), 90), (DOOR_CUT, (-865, 1450, G), 0)]
    # B 는 A 보다 1.3m 서쪽 줄로 달려 북쪽 카메라에서 둘이 겹치지 않는다
    B_PATH = [(RUN0 + TURN + 0.2, B0, 180), (13.0, (-1120, 650, G), 180), (13.3, (-1130, 740, G), 90),
              (15.5, (-1100, 1700, G), 90), (DOOR_CUT, (-900, 1720, G), 0)]

    # 옥상 계단실 (LPLab 3x3m 벽 키트, 시퀀스 안에서만 있는 소품): 옥상 북서쪽 x -620..-320, y 1550..1850.
    # 문은 동쪽(+X) 벽(문 구멍 y 1625..1775). 벽 메시는 로컬 X 로 300 폭, 로컬 -Y 로 25 두께 -> yaw 로 두께를 안쪽으로
    HX0, HX1, HY0, HY1 = -620, -320, 1550, 1850
    HCX, HCY = (HX0 + HX1) / 2, (HY0 + HY1) / 2
    for label, mesh, pos, yaw in [
        ('Stair_DoorWall', 'SM_Wall_Door_3x3_01', (HX1, HCY, ROOF), 270),
        ('Stair_WallW', 'SM_Wall_3x3', (HX0, HCY, ROOF), 90),
        ('Stair_WallN', 'SM_Wall_3x3', (HCX, HY1, ROOF), 0),
        ('Stair_WallS', 'SM_Wall_3x3', (HCX, HY0, ROOF), 180),
        ('Stair_WallW_In', 'SM_Wall_3x3', (HX0 + 26, HCY, ROOF), 270),  # 벽이 한쪽 면만 그려져 문 안쪽에서 보이도록 안쪽 면
    ]:
        p = static_actor(seq, label, load(LPLAB + mesh), T)
        transform(p, T, [(0, pos, yaw)])
    roof_lid = static_actor(seq, 'Stair_Roof', load(ROOF_CEILING), T)
    transform(roof_lid, T, [(0, (HX0 - 10, HY0 - 10, ROOF + 318), 0)], scale=(0.8, 0.8, 1.0))
    # 문짝: 경첩이 로컬 원점, 로컬 +X 로 153 폭. yaw 270 이면 닫힘(-Y 로 뻗음), 바깥(+X)으로 열린다
    door = static_actor(seq, 'Stair_Door', load(LPLAB + 'SM_Door_02'), T)
    transform(door, T, [(0, (HX1 + 5, HCY + 76, ROOF), 270, 0, CONST), (FLOOD + 0.15, (HX1 + 5, HCY + 76, ROOF), 270, 0, AUTO),
                        (FLOOD + 0.6, (HX1 + 5, HCY + 76, ROOF), 355, 0, AUTO)])
    # 옥상: 계단실 안 문 양옆 벽 뒤(밖에서 안 보이는 곳)에서 기다리다가 문이 열리면 차례로 나와 자리로.
    # 마지막 자리는 에어컨 줄(x -41..41)·계단실·서로와 겹치지 않게 (PlayerStart 근처)
    A_ROOF = [(FLOOD, (HX1 - 100, HY1 - 40, ROOF), 270), (FLOOD + 0.35, (HX1 - 100, HY1 - 40, ROOF), 270),
              (FLOOD + 0.75, (HX1 - 60, HCY + 10, ROOF), 290), (FLOOD + 1.1, (HX1 + 90, HCY - 10, ROOF), 0),
              (FLOOD + 2.0, (-280, 1440, ROOF), 260)]
    B_ROOF = [(FLOOD, (HX1 - 100, HY0 + 40, ROOF), 90), (FLOOD + 0.9, (HX1 - 100, HY0 + 40, ROOF), 90),
              (FLOOD + 1.25, (HX1 - 60, HCY - 30, ROOF), 70), (FLOOD + 1.6, (HX1 + 90, HCY - 30, ROOF), 0),
              (FLOOD + 2.6, (-120, 1220, ROOF), 290)]

    for label, mesh, pos, yaw in [
        ('Prop_Bricks', 'SM_BrickPaletteStack_01a', (-150, 640, G), 0),
        ('Prop_Bags', 'SM_ConcreteBag_01a', (-520, 300, G), 20),
        ('Prop_CableReel', 'SM_CableReel', (150, 560, G), 0),
        ('Prop_Pylons', 'SM_ConstructionPylons_01a', (300, 680, G), 0),
        ('Prop_Fence', 'SM_construction_fence_01a', (350, 300, G), 90),
    ]:
        p = static_actor(seq, label, load(CON + mesh), T)
        transform(p, T, [(0, pos, yaw)])

    # 쓰나미: 서쪽 바다에서 +X 로, 물이 빠져 드러난 해안 바닥(방파제·안벽 x -75m 너머)을 건너 온다. 앞에 가리는 건물이 없다.
    # 높이 약 55~65m. FLOOD 직전 건물 서쪽 면을 덮치고, FLOOD 부터는 숨기고 물이 찬 바다를 보인다
    w = static_actor(seq, 'Tsunami_Wave', load(WAVE_MESH), T)
    wave = [(0, -36000, 0.75), (9, -26000, 0.9), (11, -22000, 0.95), (14, -14000, 1.0), (DOOR_CUT, -8000, 1.05), (FLOOD, -2600, 1.1)]
    transform(w, T, [(t, (x, 600, G - 150), 0) for t, x, _ in wave])
    wsec = w.find_tracks_by_exact_type(unreal.MovieScene3DTransformTrack)[0].get_sections()[0]
    for i, k in ((6, 3.5), (7, 5.5), (8, 5.0)):  # 다가올수록 커진다 (가로·폭(양 끝이 화면에 안 보이게 넓게)·높이)
        ch = wsec.get_all_channels()[i]
        for t, _, sc in wave:
            ch.add_key(f(t), sc * k)
    vt = w.add_track(unreal.MovieSceneVisibilityTrack)
    vs = vt.add_section()
    vs.set_range(0, f(T).value)
    vch = vs.get_all_channels()[0]
    vch.set_default(True)
    vch.add_key(f(0), True)
    vch.add_key(f(FLOOD), False)

    def keys_for(start, street, roof, pre=()):
        last_yaw = pre[-1][2] if pre else 90
        ks = [(0, start, 90, 0, CONST)] + list(pre) + [(RUN0, start, last_yaw, 0, LINEAR)]
        ks += [(t, p, y, 0, LINEAR) for t, p, y in street]
        ks += [(FLOOD - 0.02, street[-1][1], 0, 0, CONST)]       # 출입문 앞 (화면 밖)
        ks += [(roof[0][0], roof[0][1], roof[0][2], 0, CONST)]  # 옥상 계단실 안 벽 뒤 (밖에서 안 보임)
        ks += [(t, p, y, 0, LINEAR) for t, p, y in roof[1:]]
        ks += [(roof[-1][0] + 0.7, roof[-1][1], 360, 0, CONST)]  # 목표 T2 타워 쪽(동쪽)으로 돌아선다
        return actor_keys(ks)

    a = skel_actor(seq, 'Worker_A', worker, T)
    transform(a, T, keys_for(A0, A_PATH, A_ROOF))
    a_clips = [(ANIM + 'A_Digging', 0, 7), (ANIM + 'A_StartledReaction', 7, RUN0 - 0.2), (IDLE, RUN0 - 0.2, RUN0),
               (ANIM + 'A_PanicRun', RUN0, DOOR_CUT), (IDLE, DOOR_CUT, A_ROOF[1][0]),
               (ANIM + 'A_PanicRun', A_ROOF[1][0], A_ROOF[-1][0]), (ANIM + 'A_CatchBreath', A_ROOF[-1][0], T)]
    a_layers = [(IDLE, 0, 7.2, 0.8)]  # Idle 을 섞어 허리 숙임을 약하게
    anims(seq, a, a_clips, layers=a_layers)

    # 삽: 일하는 컷(~7초) 동안 두 손에 쥐고, 놀라는 컷부터는 A 발치 옆(동쪽) 바닥에 떨어져 누워 있다 (컷 전환 순간에 바뀜)
    shovel_mesh = load(SHOVEL_MESH)
    if shovel_mesh:
        sh = static_actor(seq, 'Shovel', shovel_mesh, T)
        DIG_END = 7.0
        if attach(sh, a, seq, 'hand_r', DIG_END):
            ks = shovel_keys(worker, a_clips, a_layers, START - 0.3, DIG_END - 1.0 / FPS)
            lie = unreal.MathLibrary.make_rot_from_zy(unreal.Vector(0.2, 1, 0), unreal.Vector(0, 0, 1))
            ks.append((DIG_END, (A0[0] + 70, A0[1] + 30, G + 2.5), lie.yaw, lie.pitch, CONST, lie.roll))
            transform(sh, T, ks)
    else:
        say('SM_SOShovel 없음 - Scripts/Props/BuildProps.py 를 먼저 실행')

    # B: 놀란 뒤 서쪽(해안)으로 돌아 가리킨다
    b = skel_actor(seq, 'Worker_B', worker, T)
    transform(b, T, keys_for(B0, B_PATH, B_ROOF, pre=[(8.4, B0, 90, 0, LINEAR), (8.9, B0, 180, 0, CONST)]))
    anims(seq, b, [(ANIM + 'A_CatchBreath', 0, 7), (ANIM + 'A_StartledReaction', 7, 8.6),
                   (ANIM + 'A_PointingForward', 8.6, RUN0), (NATIVE_RUN, RUN0, DOOR_CUT), (IDLE, DOOR_CUT, B_ROOF[1][0]),
                   (NATIVE_RUN, B_ROOF[1][0], B_ROOF[-1][0]), (IDLE, B_ROOF[-1][0], T)])  # A 와 다른 달리기

    def at(path, start, t):
        """경로 위 t 초 위치"""
        pts = [(RUN0, start)] + [(k[0], k[1]) for k in path]
        if t <= pts[0][0]:
            return start
        for (t0, p0), (t1, p1) in zip(pts, pts[1:]):
            if t <= t1:
                u = (t - t0) / max(t1 - t0, 1e-3)
                return tuple(p0[i] + (p1[i] - p0[i]) * u for i in range(3))
        return pts[-1][1]

    def mid(t):
        pa, pb = at(A_PATH, A0, t), at(B_PATH, B0, t)
        return ((pa[0] + pb[0]) / 2, (pa[1] + pb[1]) / 2, G + 110)

    # 컷2: 서쪽에서 본 옆모습. 건물 벽을 보고 일하는 두 인부
    c2 = camera(seq, 'Cam02_Working', T, [(START, (-1550, 260, 190), (-420, 480, 110)),
                                          (7, (-1500, 280, 180), (-420, 480, 110))])
    # 컷3: A 앞-오른쪽(북서쪽, 벽 앞) 미디엄 클로즈업. 놀라며 오른쪽(서쪽 해안)으로 고개를 돌린다
    c3 = camera(seq, 'Cam03_FaceA', T, [(7, (A0[0] - 300, A0[1] + 110, 150), (A0[0], A0[1], 118)),
                                        (9, (A0[0] - 280, A0[1] + 100, 148), (A0[0], A0[1], 118))])
    # 컷4: 인부들 뒤(동쪽) 바닥 가까이에서 서쪽을 올려다본다. 앞에 B, 멀리 드러난 해안 바닥 위로 솟은 물벽
    c4 = camera(seq, 'Cam04_SeeWave', T, [(9, (320, 180, 60), (-24000, 500, 4200)),
                                          (11, (340, 190, 70), (-20000, 500, 4600))])
    # 컷5: 뒤(동쪽)에서 서쪽으로 달려가는 두 인부를 따라간다. 그 앞으로 다가오는 물벽
    c5 = camera(seq, 'Cam05_RunAway', T, [(t, (mid(t)[0] + 650, 250, 180), (mid(t)[0] - 400, mid(t)[1], 260))
                                          for t in (11, 12, 13)] + [(14, (-400, 300, 200), (-1000, 900, 200))])
    # 컷6: 건물 서쪽 길 북서쪽에서 모퉁이를 돌아 출입문 앞까지 뛰어오는 두 인부 (문 앞에 닿는 순간 컷).
    #       약 10m 북서쪽에서. 문 앞 두 자리(y 1450 / 1720)가 화면 좌우로 갈라져 겹치지 않는다
    c6 = camera(seq, 'Cam06_ToDoor', T, [(14, (-1950, 2050, 240), (-1050, 950, 120)),
                                         (DOOR_CUT, (-1930, 2040, 230), (-930, 1580, 120))])
    # 컷7: 건물 동쪽 큰길 낮은 곳에서 서쪽을 본다. 물벽이 큰길로 밀려든다 (오른쪽은 출발 건물 남쪽 벽)
    c7 = camera(seq, 'Cam07_WaveHits', T, [(DOOR_CUT, (900, 300, 140), (-6000, 500, 2000)),
                                           (FLOOD, (950, 290, 150), (-2600, 500, 2600))])
    # 컷8: 옥상. 계단실 문이 열리고 두 인부가 차례로 뛰어나와 자리에서 타워 쪽으로 돌아선다 (동쪽 난간 위 허공에서)
    c8 = camera(seq, 'Cam08_Roof', T, [(FLOOD, (480, 1290, ROOF + 215), (HX1, HCY - 40, ROOF + 130)),
                                       (21.0, (720, 1240, ROOF + 260), (-200, 1330, ROOF + 110))])
    # 컷9: 인부 등 뒤에서 목표 T2 타워(98m)를 올려다보며 틸트 업. 바다 쪽에서 구조 헬기가 타워 위로 날아온다
    c9 = camera(seq, 'Cam09_LookUp', T, [(21.0, (-900, 1380, ROOF + 120), (0, 1330, ROOF + 500)),
                                         (22.9, (-980, 1380, ROOF + 230), (9000, GOAL_FLARE[1], GOAL_ROOF_Z - 500)),
                                         (T, (-1000, 1380, ROOF + 260), (GOAL_FLARE[0], GOAL_FLARE[1], GOAL_ROOF_Z + 900))])

    heli_mesh = load(HELI_MESH)
    ext = heli_mesh.get_bounds().box_extent
    hs = 1400.0 / max(ext.x * 2, ext.y * 2, 1.0)
    heli = skel_actor(seq, 'Rescue_Heli', heli_mesh, T)
    # 동쪽 바다에서 일정 속도로 -X 로 날아와 마지막 컷 끝에 T2 타워 위에 다다른다
    HELI_Z = GOAL_ROOF_Z + 2600
    transform(heli, T, [(0, (GOAL_FLARE[0] + 18000, GOAL_FLARE[1], HELI_Z), HELI_YAW, 5, LINEAR),
                        (T, (GOAL_FLARE[0] + 600, GOAL_FLARE[1], HELI_Z), HELI_YAW, 5, LINEAR)], scale=(hs, hs, hs))
    anims(seq, heli, [(HELI_ANIM, 0, T)])
    cut_track(seq, [(c2, START, 7), (c3, 7, 9), (c4, 9, 11), (c5, 11, 14), (c6, 14, DOOR_CUT),
                    (c7, DOOR_CUT, FLOOD), (c8, FLOOD, 21.0), (c9, 21.0, T)])
    fade(seq, T, [(START, 1), (START + 0.8, 0), (23.5, 0), (T, 1)])
    eal.save_loaded_asset(seq)
    say('built LS_Intro (%.1fs) wave from west coast' % T)


# ---------------------------------------------------------------- 탈출
def build_escape():
    T = 15.0
    seq = new_sequence('LS_Escape', T)
    if not seq:
        return
    worker = load(WORKER_MESH)
    # 연출은 그레이박스 옥상(조명탄 (300,0), 바닥 Z 3000, 바다 -X)에서 다듬은 그대로 쓰고,
    # T2 옥상으로 180도 돌려 옮긴다 (T2 옥상이 그레이박스 옥상을 돌려 놓은 것과 같은 크기·배치)
    ROOF = GOAL_ROOF_Z
    DZ = GOAL_ROOF_Z - 3000.0

    def M(p):
        """그레이박스 탈출 좌표 (x, y, z) -> T2 옥상 좌표 (조명탄 기준 180도 회전, 높이는 옥상 차이만큼)"""
        return (GOAL_FLARE[0] + 300 - p[0], GOAL_FLARE[1] - p[1], p[2] + DZ)

    def MR(p):
        """z 가 이미 새 옥상 기준(ROOF + ...)인 좌표"""
        return (GOAL_FLARE[0] + 300 - p[0], GOAL_FLARE[1] - p[1], p[2])

    A, B = MR((150, -120, ROOF)), MR((150, 150, ROOF))  # 옥상 조명탄 앞, 바다(+X)를 봄

    a = skel_actor(seq, 'Worker_A', worker, T)
    transform(a, T, actor_keys([(0, A, 0)]))
    a_clips = [(ANIM + 'A_RaiseFlare', 0, 6), (ANIM + 'A_HelicopterWave', 6, 11), (ANIM + 'A_Cheering', 11, T)]
    anims(seq, a, a_clips)

    b = skel_actor(seq, 'Worker_B', worker, T)
    transform(b, T, actor_keys([(0, B, 0)]))
    # B 는 A 와 같은 동작을 같은 타이밍에 하지 않는다 (인트로 리뷰 "둘이 똑같음"과 같은 문제 예방):
    # 조명탄에 놀람 -> 헬기 오는 바다 쪽을 가리킴 -> A 보다 늦게, 조금 느리게 손 흔들기 -> A 보다 먼저 환호
    anims(seq, b, [(IDLE, 0, 1.2), (ANIM + 'A_StartledReaction', 1.2, 3.4), (ANIM + 'A_PointingForward', 3.4, 6.6),
                   (ANIM + 'A_HelicopterWave', 6.6, 10.4, {'rate': 0.92}), (ANIM + 'A_Cheering', 10.4, T, {'rate': 0.9})])

    # 손에 든 조명탄 (A_RaiseFlare 는 왼손을 든다)
    # 맵 옥상의 조명탄과 같은 메시·크기(4배)로 손에 쥔다. 바닥 쪽을 쥐고, 들어 올린 순간 둥근 끝이 위를 향한다
    fl = static_actor(seq, 'Flare_Hand', load(FLARE_MESH), T)
    if attach(fl, a, seq, 'hand_l', T):
        gl, gr = flare_grip(worker, load(ANIM + 'A_RaiseFlare'))
        transform(fl, T, [(0, gl, gr.yaw, gr.pitch, AUTO, gr.roll)], scale=(FLARE_SCALE,) * 3)
        # 4차 리뷰: 손에 붙인 연기는 손을 흔들면 기둥째 따라 움직였다.
        # 연기는 손에서 떼어 월드에 두고, 덩어리마다 '태어난 순간의 조명탄 끝 위치'에서 올라가게 한다
        anchor = flare_trail(worker, a_clips, A, 0 + MESH_YAW, gl, gr, T)
        sm, sm_t = spawnable(seq, unreal.StaticMeshActor, 'Flare_Smoke', T)
        sm_c = sm_t.get_editor_property('static_mesh_component')
        sm_c.set_editor_property('mobility', unreal.ComponentMobility.MOVABLE)
        sm_c.set_static_mesh(load(SMOKE_MESH))
        sm_c.set_material(0, load(TRAIL_SMOKE_MAT))
        sm_c.set_editor_property('cast_shadow', False)
        transform(sm, T, [(0, anchor, 0)])
        trail_clock(seq, T)
    else:
        transform(fl, T, [(0, (A[0], A[1] + 40, ROOF + 100), 0)], scale=(FLARE_SCALE,) * 3)
    # 맵에 놓인 조명탄은 인부가 집어 든 것이므로 시퀀스 동안 숨긴다
    hide_level_actor(seq, ROOFTOP_FLARE_LABEL, T)

    # 타는 불꽃·연기·불티·붉은 빛 (BuildFlareFX.py 로 생성). 조명탄 둥근 끝(CAP)에 붙인다.
    # 부모(조명탄)가 4배라 이펙트는 1/4 로 되돌린다. 연기·불꽃은 월드 위쪽으로 움직인다
    fx_bp = load(FLARE_FX_BP)
    if fx_bp:
        fx, _ = spawnable(seq, fx_bp.generated_class(), 'Flare_FX', T)
        if attach(fx, fl, seq, '', T):
            transform(fx, T, [(0, FLARE_CAP, 0)], scale=(1 / FLARE_SCALE,) * 3)
        else:
            transform(fx, T, [(0, (A[0], A[1] + 40, ROOF + 130), 0)])

    # 쏘아 올리는 신호탄은 사용하지 않는다 (사용자 결정). 손 조명탄의 붉은 연기 기둥이 신호 역할
    # 구조 헬기: 바다 쪽에서 날아와 옥상 위에 정지
    heli_mesh = load(HELI_MESH)
    # Fab 헬기 메시는 원본 단위가 커서(수 km) 기체 길이 약 14m 로 맞춘다
    ext = heli_mesh.get_bounds().box_extent
    hs = 1400.0 / max(ext.x * 2, ext.y * 2, 1.0)
    say('heli scale %.5f (mesh %.0f x %.0f cm)' % (hs, ext.x * 2, ext.y * 2))
    heli = skel_actor(seq, 'Rescue_Heli', heli_mesh, T)
    # 접근(기수 5도 숙임) -> 도착 직전 기수를 들며 감속(-10도) -> 옥상 위 정지 비행(위아래 살짝 흔들림)
    transform(heli, T, [(0, M((-12000, 0, 5200)), HELI_YAW, 5), (7, M((-9000, 0, 5000)), HELI_YAW, 5),
                        (9.5, M((-1700, 0, 4150)), HELI_YAW, 4), (10.5, M((-880, 0, 3960)), HELI_YAW, -10),
                        (11.5, M((-660, 0, 3890)), HELI_YAW, -2), (12.5, M((-620, 15, 3915)), HELI_YAW, 1),
                        (13.5, M((-600, -10, 3870)), HELI_YAW, -1), (14.4, M((-590, 10, 3905)), HELI_YAW, 0.5),
                        (T, M((-585, 0, 3885)), HELI_YAW, 0)], scale=(hs, hs, hs))
    anims(seq, heli, [(HELI_ANIM, 0, T)])

    # 2차 리뷰: 전체적으로 너무 가까웠음(시네 카메라 35mm 는 화각이 좁다). 4~7m 이상 떨어뜨린다
    # 컷1: A 정면-왼쪽 약 4.7m 미디엄 샷. 조명탄을 드는 상반신과 피어오르는 연기가 함께 보인다
    c1 = camera(seq, 'Cam01_HandFlare', T, [(0, (A[0] + 430, A[1] + 210, ROOF + 165), (A[0], A[1] + 20, ROOF + 140)),
                                            (2, (A[0] + 390, A[1] + 190, ROOF + 165), (A[0], A[1] + 20, ROOF + 145))])
    # 컷2: 인부들 뒤-옆 약 7m 로우 앵글. 놀라 가리키는 B 와 조명탄을 든 A 를 잡고, 붉은 연기 기둥을 따라 틸트 업
    c2 = camera(seq, 'Cam02_SmokeUp', T, [(2, (A[0] - 600, A[1] + 420, ROOF + 70), (A[0], A[1] - 135, ROOF + 170)),
                                          (5, (A[0] - 640, A[1] + 440, ROOF + 80), (A[0] + 60, A[1], ROOF + 650))])
    # 컷3: 바다 위 헬기 뒤에서 건물 쪽을 본다. 앞에 헬기, 멀리 옥상의 붉은 연기 기둥 (개선안 2: 이전엔 헬기가 화면 밖)
    c3 = camera(seq, 'Cam03_CityWide', T, [(5, M((-14500, -1800, 5500)), M((0, 0, 3600))), (8, M((-13000, -1500, 5400)), M((0, 0, 3600)))])
    c4 = camera(seq, 'Cam04_HeliArrive', T, [(8, MR((900, -900, ROOF + 250)), M((-6000, 0, 4600))),
                                             (11, MR((900, -900, ROOF + 250)), M((-700, 0, 3900)))], focus=1900)
    # 컷5: 인부 정면 약 7m. 둘이 손 흔들고 환호하는 전신
    c5 = camera(seq, 'Cam05_Workers', T, [(11, MR((-520, -260, ROOF + 190)), MR((150, 15, ROOF + 130))),
                                          (13, MR((-480, -240, ROOF + 185)), MR((150, 15, ROOF + 130)))])
    # 컷6: 인부 등 뒤에서 크레인 아웃. 인부·옥상·떠 있는 헬기가 한 화면에 (개선안 6)
    # 4차 리뷰: 헬기와 연기가 화면을 꽉 채웠음 -> 약 2배 멀리서 시작해 더 높이·멀리 빠진다. 거리 변화가 커서 조리개를 조여 전부 선명하게
    c6 = camera(seq, 'Cam06_CraneOut', T, [(13, MR((1400, 800, ROOF + 350)), MR((-150, 0, ROOF + 380))),
                                           (T, MR((3200, 1800, ROOF + 1800)), MR((-250, 0, ROOF + 450)))], focus=2500, aperture=11)
    cut_track(seq, [(c1, 0, 2), (c2, 2, 5), (c3, 5, 8), (c4, 8, 11), (c5, 11, 13), (c6, 13, T)])
    fade(seq, T, [(0, 0), (14, 0), (T, 1)])
    eal.save_loaded_asset(seq)
    say('built LS_Escape (%.0fs)' % T)


try:
    if not eal.does_directory_exist(SEQ_DIR):
        eal.make_directory(SEQ_DIR)
    only = os.environ.get('CINE_ONLY', '')
    # 맵 액터를 시퀀스에 묶기(숨기기) 위해 시퀀스를 만들기 전에 맵을 연다. 맵은 저장하지 않는다
    unreal.EditorLoadingAndSavingUtils.load_map(MAP_PATH)
    if only in ('', 'intro'):
        build_intro()
    if only in ('', 'escape'):
        build_escape()
    # 다시 만든 시퀀스에 소리도 다시 넣는다 (소리 에셋이 없으면 건너뜀)
    import AddCinematicAudio  # noqa: E402
    AddCinematicAudio.run()
except Exception as e:
    import traceback
    say('FAILED: %s\n%s' % (e, traceback.format_exc()))
    raise
finally:
    shots = os.environ.get('CINE_SHOTS')
    if shots:
        import json
        open(shots, 'w', encoding='utf-8').write(json.dumps(SHOTS))
    out = os.environ.get('CINE_LOG')
    if out:
        open(out, 'w', encoding='utf-8').write('\n'.join(log))
