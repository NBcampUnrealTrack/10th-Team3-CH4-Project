"""인트로/탈출 시네마틱 Level Sequence 뼈대 생성 (L_ClimbGraybox 좌표 기준).

실행 (에디터를 닫은 상태):
  & 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/CH4/CH4.uproject" `
    -run=pythonscript "-script=$PWD/Scripts/Cinematics/BuildCinematicSequences.py" `
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

- 맵은 수정하지 않는다. 모든 배우/카메라/소품은 시퀀스의 Spawnable 이다.
- 이미 있는 시퀀스는 건드리지 않는다. 다시 만들려면 $env:CINE_REBUILD='1' (손으로 고친 내용은 사라진다).
- 쓰나미 벽, 조명탄 불꽃, 공사장 바닥은 회색 기본 도형 임시물이다.
"""
import math
import os
import sys
import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import flare_trail as FT  # noqa: E402

# 지금 좌표·옥상 조명탄(RooftopFlare)은 그레이박스 기준. 그레이박스에서는 시네마틱을 쓰지 않고,
# 팀원이 만든 실제 맵으로 옮길 때 이 경로와 좌표(카메라·인부·헬기 위치)를 다시 맞춘다
MAP_PATH = '/Game/Stick_On/Maps/L_ClimbGraybox'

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
TRAIL_SMOKE_MAT = '/Game/Stick_On/Cinematics/FX/M_SOFlareTrailSmoke'  # BuildFlareFX.py
ROOFTOP_FLARE_LABEL = 'RooftopFlare'  # 맵에 놓인 조명탄. 인부가 집어 든 것으로 보이도록 시퀀스 동안 숨긴다
CUBE = '/Engine/BasicShapes/Cube'
SPHERE = '/Engine/BasicShapes/Sphere'
CON = '/Game/Construction_VOL1/Meshes/'

# 플레이어 BP 의 메시가 -90 yaw 로 붙어 있으므로 같은 보정을 준다
MESH_YAW = -90.0
HELI_YAW = 180.0  # Fab 헬기 기수가 로컬 -X 라서 +X 로 날 때 180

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


def bone_cs(mesh, anim, bone, t):
    """애니메이션 t 초에서 bone 의 컴포넌트 공간 트랜스폼"""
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
    chain = _CHAINS[key]
    xf = unreal.Transform()
    for name in reversed(chain):
        xf = unreal.AnimationLibrary.get_bone_pose_for_time(anim, name, t, False).multiply(xf)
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


def flare_grip(worker_mesh, raise_anim):
    """조명탄을 들어 올린 순간 손(hand_l)에서 조명탄이 똑바로 위를 향하도록 하는 소켓 기준 위치·회전"""
    L = unreal.AnimationLibrary.get_sequence_length(raise_anim)
    best = max((bone_cs(worker_mesh, raise_anim, 'hand_l', L * i / 40) for i in range(41)), key=lambda x: x.translation.z)
    up_in_hand = best.rotation.unrotate_vector(unreal.Vector(0, 0, 1))
    axis = [FLARE_CAP[i] - FLARE_BASE[i] for i in range(3)]
    q = rot_between(axis, (up_in_hand.x, up_in_hand.y, up_in_hand.z))
    grip = unreal.Vector(*[(FLARE_BASE[i] + (FLARE_CAP[i] - FLARE_BASE[i]) * FLARE_GRIP) * FLARE_SCALE for i in range(3)])
    loc = q.rotate_vector(grip) * -1.0
    r = q.rotator()
    say('flare grip: hand peak z=%.0f loc=%s rot=%s' % (best.translation.z, loc, r))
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
    for i in range(0, 256, 17):
        say('   t=%.1f cap=%s' % (FT.TRAIL_SECONDS * i / 255, [round(v) for v in pts[i]]))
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


def build_intro():
    T = 22.0
    seq = new_sequence('LS_Intro', T)
    if not seq:
        return
    worker = load(WORKER_MESH)
    FLOOR = 50.0  # Dock_Start 윗면 높이
    RUN0, TURN, RUN1 = 12.5, 0.5, 17.5
    RUN_SPEED = 200.0  # cm/s. 달리기 애니메이션 보폭에 맞춘 이동 속도
    A1, B1 = (-1400, -250, FLOOR), (-1400, 250, FLOOR)  # PlayerStart_0/1 위치
    dist = RUN_SPEED * (RUN1 - RUN0 - TURN)
    A0 = (A1[0] - dist, -100, FLOOR)
    B0 = (A1[0] - dist + 100, 150, FLOOR)
    DX = A0[0] - (-3450)  # 처음 배치 기준(-3450)에서 공사장 전체를 옮긴 양

    def sx(x):
        return x + DX

    # 공사장 바닥(임시, 부두 서쪽 끝 X=-1800 에 이어짐) + 소품
    west = sx(-4000)
    g = static_actor(seq, 'TEMP_SiteGround', load(CUBE), T)
    transform(g, T, [(0, ((west - 1800) / 2, 0, 0), 0)], scale=((-1800 - west) / 100.0, 16, 1))
    for label, mesh, pos, yaw in [
        ('Prop_Bricks', 'SM_BrickPaletteStack_01a', (sx(-3650), -350, FLOOR), 0),
        ('Prop_Bags', 'SM_ConcreteBag_01a', (sx(-3250), -300, FLOOR), 20),
        ('Prop_Fence', 'SM_construction_fence_01a', (sx(-3900), 450, FLOOR), 0),
        ('Prop_CableReel', 'SM_CableReel', (sx(-3050), 450, FLOOR), 0),
        ('Prop_Barrel', 'SM_Barrel_01', (sx(-3750), -600, FLOOR), 0),
        ('Prop_Pylons', 'SM_ConstructionPylons_01a', (sx(-2900), 650, FLOOR), 0),
    ]:
        p = static_actor(seq, label, load(CON + mesh), T)
        transform(p, T, [(0, pos, yaw)])

    # 쓰나미: 앞으로 말리는 물마루 메시. 앞 입술이 원점+480. 마지막 컷 카메라(X≈-2100) 뒤에서 멈춘다
    w = static_actor(seq, 'Tsunami_Wave', load(WAVE_MESH), T)
    wave = [(0, -21000, 0.7), (9, -16000, 0.8), (12, -12000, 0.9), (16, -8000, 1.0), (19, -5600, 1.1), (22, -4600, 1.15)]
    transform(w, T, [(t, (x, 0, -150), 0) for t, x, _ in wave])
    wsec = w.find_tracks_by_exact_type(unreal.MovieScene3DTransformTrack)[0].get_sections()[0]
    for i in (6, 7, 8):  # 다가올수록 커진다
        ch = wsec.get_all_channels()[i]
        for t, _, sc in wave:
            ch.add_key(f(t), sc * (1.0 if i < 8 else 1.2))

    # 인부 A: 삽질(약하게) -> 놀람 -> 돌아서 도망 -> 땀 닦기
    a = skel_actor(seq, 'Worker_A', worker, T)
    a_step = (A0[0] + RUN_SPEED * TURN * 0.5, A0[1], FLOOR)
    transform(a, T, actor_keys([(0, A0, 90, 0, CONST), (RUN0, A0, 90, 0, LINEAR),
                                (RUN0 + TURN, a_step, 0, 0, LINEAR), (RUN1, A1, 0, 0, CONST)]))
    anims(seq, a, [(ANIM + 'A_Digging', 0, 7), (ANIM + 'A_StartledReaction', 7, 10.6), (IDLE, 10.6, RUN0),
                   (ANIM + 'A_PanicRun', RUN0, RUN1), (ANIM + 'A_CatchBreath', RUN1, T)],
          layers=[(IDLE, 0, 7.2, 0.8)])  # Idle 을 섞어 허리 숙임을 약하게

    # 인부 B: 땀 닦기 -> 놀람 -> 바다 쪽으로 돌아 가리키기 -> 돌아서 도망 -> 대기
    b = skel_actor(seq, 'Worker_B', worker, T)
    b_step = (B0[0] + RUN_SPEED * TURN * 0.5, B0[1], FLOOR)
    transform(b, T, actor_keys([(0, B0, 90, 0, CONST), (8.8, B0, 90, 0, LINEAR), (9.3, B0, 180, 0, CONST),
                                (RUN0, B0, 180, 0, LINEAR), (RUN0 + TURN, b_step, 360, 0, LINEAR),
                                (RUN1, B1, 360, 0, CONST)]))
    anims(seq, b, [(ANIM + 'A_CatchBreath', 0, 7), (ANIM + 'A_StartledReaction', 7, 9),
                   (ANIM + 'A_PointingForward', 9, RUN0), (NATIVE_RUN, RUN0, RUN1), (IDLE, RUN1, T)])  # A 와 다른 달리기

    def lerp(p, q, t):
        return tuple(p[i] + (q[i] - p[i]) * t for i in range(3))

    def mid(t):
        u = min(max((t - RUN0) / (RUN1 - RUN0), 0), 1)
        pa, pb = lerp(A0, A1, u), lerp(B0, B1, u)
        return ((pa[0] + pb[0]) / 2, (pa[1] + pb[1]) / 2, FLOOR + 110)

    site = (sx(-3000), 0, 100)
    c1 = camera(seq, 'Cam01_Aerial', T, [(0, (sx(-9000), -3500, 4000), site), (4, (sx(-5600), -1800, 1500), site)])
    c2 = camera(seq, 'Cam02_Working', T, [(4, (sx(-3420), 620, 175), (sx(-3400), 0, 120)),
                                          (7, (sx(-3420), 540, 170), (sx(-3400), 0, 120))])
    # A 정면 앞-왼쪽 2.5m 미디엄 클로즈업 (B 를 가로지르지 않는 각도)
    c3 = camera(seq, 'Cam03_FaceA', T, [(7, (A0[0] - 240, A0[1] + 230, 165), (A0[0], A0[1], 140)),
                                        (9, (A0[0] - 215, A0[1] + 205, 162), (A0[0], A0[1], 140))])
    c4 = camera(seq, 'Cam04_SeeWave', T, [(9, (sx(-3150), 330, 210), (-12000, 0, 500)),
                                          (12, (sx(-3170), 340, 215), (-11000, 0, 500))])
    c5 = camera(seq, 'Cam05_Tracking', T, [(t, (mid(t)[0] + 150, 700, 170), mid(t)) for t in (12, 13.5, 15, 16)])
    # 건물 앞(부두)에서 바다 쪽을 본다: 인부들이 카메라 쪽으로 달려오고 뒤로 파도
    c6 = camera(seq, 'Cam06_Arrive', T, [(16, (-1120, -720, 300), (-2300, 0, 260)),
                                         (19, (-1120, -660, 280), (-2000, 0, 300))])
    # 인부 등 뒤에서 건물을 올려다보며 틸트 업. 카메라 머리 위에서 구조 헬기가 나타나
    # 화면 위 -> 아래(옥상 쪽)로 지나간다. 시네 카메라 기본 화각이 세로 ~22도라 20.6초에 미리 올려다본다
    c7 = camera(seq, 'Cam07_LookUp', T, [(19, (-2100, 60, 120), (-1300, 0, 600)),
                                         (20.6, (-2180, 60, 230), (-1050, 0, 3300)),
                                         (22, (-2200, 60, 260), (-1000, 0, 3400))])

    heli_mesh = load(HELI_MESH)
    ext = heli_mesh.get_bounds().box_extent
    hs = 1400.0 / max(ext.x * 2, ext.y * 2, 1.0)
    heli = skel_actor(seq, 'Rescue_Heli', heli_mesh, T)
    # 헬기 메시 앞(기수)은 로컬 -X -> yaw 180 이면 +X(바다 -> 건물)로 기수 진행. pitch + 는 기수 숙임
    # 바다 쪽에서 일정 속도(650cm/s)로 건물 쪽으로 날아와 20.5초쯤 Cam07 화면 위로 들어온다
    HELI_Z = 5000
    transform(heli, T, [(0, (-14725, 0, HELI_Z), HELI_YAW, 5, LINEAR),
                        (T, (-425, 0, HELI_Z), HELI_YAW, 5, LINEAR)], scale=(hs, hs, hs))
    anims(seq, heli, [(HELI_ANIM, 0, T)])
    cut_track(seq, [(c1, 0, 4), (c2, 4, 7), (c3, 7, 9), (c4, 9, 12), (c5, 12, 16), (c6, 16, 19), (c7, 19, T)])
    fade(seq, T, [(0, 1), (1, 0), (21, 0), (22, 1)])
    eal.save_loaded_asset(seq)
    say('built LS_Intro (%.0fs), run %.0fcm, site shifted %.0fcm' % (T, dist, DX))


# ---------------------------------------------------------------- 탈출
def build_escape():
    T = 15.0
    seq = new_sequence('LS_Escape', T)
    if not seq:
        return
    worker = load(WORKER_MESH)
    ROOF = 3000.0
    A, B = (150, -120, ROOF), (150, 150, ROOF)  # 옥상 조명탄(300,0) 앞, 바다(-X)를 봄

    a = skel_actor(seq, 'Worker_A', worker, T)
    transform(a, T, actor_keys([(0, A, 180)]))
    a_clips = [(ANIM + 'A_RaiseFlare', 0, 6), (ANIM + 'A_HelicopterWave', 6, 11), (ANIM + 'A_Cheering', 11, T)]
    anims(seq, a, a_clips)

    b = skel_actor(seq, 'Worker_B', worker, T)
    transform(b, T, actor_keys([(0, B, 180)]))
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
        anchor = flare_trail(worker, a_clips, A, 180 + MESH_YAW, gl, gr, T)
        sm, sm_t = spawnable(seq, unreal.StaticMeshActor, 'Flare_Smoke', T)
        sm_c = sm_t.get_editor_property('static_mesh_component')
        sm_c.set_editor_property('mobility', unreal.ComponentMobility.MOVABLE)
        sm_c.set_static_mesh(load(SMOKE_MESH))
        sm_c.set_material(0, load(TRAIL_SMOKE_MAT))
        sm_c.set_editor_property('cast_shadow', False)
        transform(sm, T, [(0, anchor, 0)])
        trail_clock(seq, T)
    else:
        transform(fl, T, [(0, (A[0], A[1] - 40, ROOF + 100), 0)], scale=(FLARE_SCALE,) * 3)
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
            transform(fx, T, [(0, (A[0], A[1] - 40, ROOF + 130), 0)])

    # 쏘아 올리는 신호탄은 사용하지 않는다 (사용자 결정). 손 조명탄의 붉은 연기 기둥이 신호 역할
    # 구조 헬기: 바다 쪽에서 날아와 옥상 위에 정지
    heli_mesh = load(HELI_MESH)
    # Fab 헬기 메시는 원본 단위가 커서(수 km) 기체 길이 약 14m 로 맞춘다
    ext = heli_mesh.get_bounds().box_extent
    hs = 1400.0 / max(ext.x * 2, ext.y * 2, 1.0)
    say('heli scale %.5f (mesh %.0f x %.0f cm)' % (hs, ext.x * 2, ext.y * 2))
    heli = skel_actor(seq, 'Rescue_Heli', heli_mesh, T)
    # 접근(기수 5도 숙임) -> 도착 직전 기수를 들며 감속(-10도) -> 옥상 위 정지 비행(위아래 살짝 흔들림)
    transform(heli, T, [(0, (-12000, 0, 5200), HELI_YAW, 5), (7, (-9000, 0, 5000), HELI_YAW, 5),
                        (9.5, (-1700, 0, 4150), HELI_YAW, 4), (10.5, (-880, 0, 3960), HELI_YAW, -10),
                        (11.5, (-660, 0, 3890), HELI_YAW, -2), (12.5, (-620, 15, 3915), HELI_YAW, 1),
                        (13.5, (-600, -10, 3870), HELI_YAW, -1), (14.4, (-590, 10, 3905), HELI_YAW, 0.5),
                        (T, (-585, 0, 3885), HELI_YAW, 0)], scale=(hs, hs, hs))
    anims(seq, heli, [(HELI_ANIM, 0, T)])

    # 2차 리뷰: 전체적으로 너무 가까웠음(시네 카메라 35mm 는 화각이 좁다). 4~7m 이상 떨어뜨린다
    # 컷1: A 정면-왼쪽 약 4.7m 미디엄 샷. 조명탄을 드는 상반신과 피어오르는 연기가 함께 보인다
    c1 = camera(seq, 'Cam01_HandFlare', T, [(0, (A[0] - 430, A[1] - 210, ROOF + 165), (A[0], A[1] - 20, ROOF + 140)),
                                            (2, (A[0] - 390, A[1] - 190, ROOF + 165), (A[0], A[1] - 20, ROOF + 145))])
    # 컷2: 인부들 뒤-옆 약 7m 로우 앵글. 놀라 가리키는 B 와 조명탄을 든 A 를 잡고, 붉은 연기 기둥을 따라 틸트 업
    c2 = camera(seq, 'Cam02_SmokeUp', T, [(2, (A[0] + 600, A[1] - 420, ROOF + 70), (A[0], 15, ROOF + 170)),
                                          (5, (A[0] + 640, A[1] - 440, ROOF + 80), (A[0] - 60, A[1], ROOF + 650))])
    # 컷3: 바다 위 헬기 뒤에서 건물 쪽을 본다. 앞에 헬기, 멀리 옥상의 붉은 연기 기둥 (개선안 2: 이전엔 헬기가 화면 밖)
    c3 = camera(seq, 'Cam03_CityWide', T, [(5, (-14500, -1800, 5500), (0, 0, 3600)), (8, (-13000, -1500, 5400), (0, 0, 3600))])
    c4 = camera(seq, 'Cam04_HeliArrive', T, [(8, (900, -900, ROOF + 250), (-6000, 0, 4600)),
                                             (11, (900, -900, ROOF + 250), (-700, 0, 3900))], focus=1900)
    # 컷5: 인부 정면 약 7m. 둘이 손 흔들고 환호하는 전신
    c5 = camera(seq, 'Cam05_Workers', T, [(11, (-520, -260, ROOF + 190), (150, 15, ROOF + 130)),
                                          (13, (-480, -240, ROOF + 185), (150, 15, ROOF + 130))])
    # 컷6: 인부 등 뒤에서 크레인 아웃. 인부·옥상·떠 있는 헬기가 한 화면에 (개선안 6)
    # 4차 리뷰: 헬기와 연기가 화면을 꽉 채웠음 -> 약 2배 멀리서 시작해 더 높이·멀리 빠진다. 거리 변화가 커서 조리개를 조여 전부 선명하게
    c6 = camera(seq, 'Cam06_CraneOut', T, [(13, (1400, 800, ROOF + 350), (-150, 0, ROOF + 380)),
                                           (T, (3200, 1800, ROOF + 1800), (-250, 0, ROOF + 450))], focus=2500, aperture=11)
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
