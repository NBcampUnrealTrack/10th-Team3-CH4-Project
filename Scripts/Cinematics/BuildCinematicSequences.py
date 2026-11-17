"""인트로/탈출 시네마틱 Level Sequence 뼈대 생성 (L_ClimbGraybox 좌표 기준).

실행 (에디터를 닫은 상태):
  & 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/CH4/CH4.uproject" `
    -run=pythonscript "-script=$PWD/Scripts/Cinematics/BuildCinematicSequences.py" `
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

- 맵은 수정하지 않는다. 모든 배우/카메라/소품은 시퀀스의 Spawnable 이다.
- 이미 있는 시퀀스는 건드리지 않는다. 다시 만들려면 $env:CINE_REBUILD='1' (손으로 고친 내용은 사라진다).
- 쓰나미 벽, 조명탄 불꽃, 공사장 바닥은 회색 기본 도형 임시물이다.
"""
import os
import unreal

SEQ_DIR = '/Game/Stick_On/Cinematics/Sequences'
ANIM = '/Game/Stick_On/Cinematics/Animations/'
FPS = 30
REBUILD = os.environ.get('CINE_REBUILD') == '1'

WORKER_MESH = '/Game/StylizedArmyPackA/Soldiers_Animations/SK_Base_A_pose_france'
IDLE = '/Game/StylizedArmyPackA/Soldiers_Animations/Idle'
HELI_MESH = '/Game/Fab/Low_Poly_Helicopter/low_poly_helicopter/SkeletalMeshes/low_poly_helicopter'
HELI_ANIM = '/Game/Fab/Low_Poly_Helicopter/low_poly_helicopter/SkeletalMeshes/low_poly_helicopter_Anim'
FLARE_MESH = '/Game/Fab/Handheld_Flare/the_flare/StaticMeshes/the_flare'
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
    """keys: [(sec, (x,y,z), yaw[, pitch[, interp]])]"""
    tr = binding.add_track(unreal.MovieScene3DTransformTrack)
    sec = tr.add_section()
    sec.set_range(0, f(seconds).value)
    ch = sec.get_all_channels()
    for k in keys:
        t, loc, yaw = k[0], k[1], k[2]
        pitch = k[3] if len(k) > 3 else 0.0
        interp = k[4] if len(k) > 4 else AUTO
        fr = f(t)
        for i, v in enumerate(loc):
            ch[i].add_key(fr, float(v), interpolation=interp)
        ch[3].add_key(fr, 0.0, interpolation=interp)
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


def camera(seq, label, seconds, shots):
    """shots: [(sec, cam_pos, look_target)] -> 카메라 하나, 위치/시선 키"""
    b, t = spawnable(seq, unreal.CineCameraActor, label, seconds)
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
    anims(seq, a, [(ANIM + 'A_RaiseFlare', 0, 6), (ANIM + 'A_HelicopterWave', 6, 11), (ANIM + 'A_Cheering', 11, T)])

    b = skel_actor(seq, 'Worker_B', worker, T)
    transform(b, T, actor_keys([(0, B, 180)]))
    anims(seq, b, [(IDLE, 0, 6), (ANIM + 'A_HelicopterWave', 6, 11), (ANIM + 'A_Cheering', 11, T)])

    # 손에 든 조명탄 (A_RaiseFlare 는 왼손을 든다)
    fl = static_actor(seq, 'Flare_Hand', load(FLARE_MESH), T)
    if attach(fl, a, seq, 'hand_l', T):
        transform(fl, T, [(0, (0, 0, 0), 0)])
    else:
        transform(fl, T, [(0, (A[0], A[1] - 40, ROOF + 100), 0)])

    # 발사된 불꽃 (임시 구)
    shot = static_actor(seq, 'TEMP_FlareShot', load(SPHERE), T)
    transform(shot, T, [(0, (A[0], A[1], ROOF - 500), 0), (2.4, (A[0], A[1], ROOF - 500), 0, 0, CONST),
                        (2.5, (A[0], A[1] - 30, ROOF + 200), 0), (5, (A[0] - 300, A[1] - 100, ROOF + 3000), 0)],
              scale=(0.3, 0.3, 0.3))

    # 구조 헬기: 바다 쪽에서 날아와 옥상 위에 정지
    heli_mesh = load(HELI_MESH)
    # Fab 헬기 메시는 원본 단위가 커서(수 km) 기체 길이 약 14m 로 맞춘다
    ext = heli_mesh.get_bounds().box_extent
    hs = 1400.0 / max(ext.x * 2, ext.y * 2, 1.0)
    say('heli scale %.5f (mesh %.0f x %.0f cm)' % (hs, ext.x * 2, ext.y * 2))
    heli = skel_actor(seq, 'Rescue_Heli', heli_mesh, T)
    transform(heli, T, [(0, (-12000, 0, 5200), HELI_YAW, 5), (7, (-9000, 0, 5000), HELI_YAW, 5),
                        (11, (-700, 0, 3900), HELI_YAW, 0), (T, (-500, 0, 3850), HELI_YAW, 0)], scale=(hs, hs, hs))
    anims(seq, heli, [(HELI_ANIM, 0, T)])

    hand = (A[0] - 10, A[1] - 20, ROOF + 150)
    c1 = camera(seq, 'Cam01_HandFlare', T, [(0, (40, -230, ROOF + 175), hand), (2, (45, -215, ROOF + 180), hand)])
    c2 = camera(seq, 'Cam02_ShotUp', T, [(2, (260, -320, ROOF + 30), (A[0], A[1], ROOF + 300)),
                                         (5, (260, -320, ROOF + 30), (A[0] - 300, A[1] - 100, ROOF + 3000))])
    c3 = camera(seq, 'Cam03_CityWide', T, [(5, (-6000, -4500, 1500), (0, 0, 4500)), (8, (-5800, -4300, 1550), (0, 0, 4800))])
    c4 = camera(seq, 'Cam04_HeliArrive', T, [(8, (700, -700, ROOF + 400), (-6000, 0, 4600)),
                                             (11, (700, -700, ROOF + 400), (-700, 0, 3900))])
    c5 = camera(seq, 'Cam05_Workers', T, [(11, (-280, 15, ROOF + 160), (150, 15, ROOF + 140)),
                                          (13, (-250, 15, ROOF + 160), (150, 15, ROOF + 140))])
    c6 = camera(seq, 'Cam06_CraneOut', T, [(13, (-300, -300, ROOF + 300), (150, 0, ROOF + 50)),
                                           (T, (-900, -900, ROOF + 1500), (150, 0, ROOF + 50))])
    cut_track(seq, [(c1, 0, 2), (c2, 2, 5), (c3, 5, 8), (c4, 8, 11), (c5, 11, 13), (c6, 13, T)])
    fade(seq, T, [(0, 0), (14, 0), (T, 1)])
    eal.save_loaded_asset(seq)
    say('built LS_Escape (%.0fs)' % T)


try:
    if not eal.does_directory_exist(SEQ_DIR):
        eal.make_directory(SEQ_DIR)
    only = os.environ.get('CINE_ONLY', '')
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
