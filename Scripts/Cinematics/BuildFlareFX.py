"""손에 든 조명탄 이펙트 (Niagara 없이 머티리얼 정점 애니메이션으로 만든 저폴리 이펙트).

- SM_SOFlarePuffs : 원점에 겹친 저폴리 구 N 개. 정점 색 R = 위상, G/B = 퍼짐 방향(랜덤)
- SM_SOFlareSparks: 원점에 겹친 작은 상자 M 개. R = 위상, G/B = 방향, A = 속도
- 머티리얼이 시간(Time)과 정점 색으로 각 덩어리를 움직이고 키우고 줄인다 (WPO)
  M_SOFlarePuffSmoke(연기), M_SOFlarePuffFlame(불꽃), M_SOFlareSparkFX(불티), M_SOFlareCore(중심), M_SOFlareFlicker(조명 깜빡임)
- BP_SOFlareHand: 위 메시 + 붉은 PointLight 를 묶은 액터. 놓기만 하면 계속 재생된다.

실행 (에디터를 닫지 않아도 되지만, 같은 에셋이 에디터에 열려 있으면 안 된다):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Cinematics/BuildFlareFX.py
    -EnablePlugins=PythonScriptPlugin,GeometryScripting -unattended -nop4 -nosplash -nullrhi
"""
import math
import os
import random
import sys
import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import flare_trail as FT  # noqa: E402

DIR = '/Game/Stick_On/Cinematics/FX'
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
GS = unreal
log = []


def say(m):
    log.append(str(m))
    unreal.log('[FlareFX] ' + str(m))


def fresh(path):
    if eal.does_asset_exist(path):
        eal.delete_asset(path)


def srgb_inv(v):
    """정적 메시 빌드가 정점 색을 sRGB 로 저장하므로, 셰이더에서 v 가 나오도록 미리 역변환"""
    return ((v + 0.055) / 1.055) ** 2.4 if v > 0.04045 else v / 12.92


def lc(r, g, b, a=1.0):
    return unreal.LinearColor(srgb_inv(r), srgb_inv(g), srgb_inv(b), srgb_inv(a))


# ------------------------------------------------------------------ 메시
def append_piece(dm, build, color):
    piece = unreal.DynamicMesh()
    build(piece)
    GS.GeometryScript_VertexColors.set_mesh_constant_vertex_color(piece, color, unreal.GeometryScriptColorFlags())
    GS.GeometryScript_MeshEdits.append_mesh(dm, piece, unreal.Transform())


def save_mesh(dm, name, bounds_ext):
    path = DIR + '/' + name
    if eal.does_asset_exist(path):
        # 이미 BP 가 참조 중일 수 있으니 지우지 않고 메시 내용만 덮어쓴다
        sm = unreal.load_asset(path)
        copts = unreal.GeometryScriptCopyMeshToAssetOptions()
        copts.set_editor_property('enable_recompute_normals', False)
        outcome = GS.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dm, sm, copts, unreal.GeometryScriptMeshWriteLOD())
    else:
        opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
        opts.set_editor_property('enable_recompute_normals', False)
        opts.set_editor_property('enable_collision', False)
        sm, outcome = GS.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opts)
    sm = unreal.load_asset(path)
    sm.set_editor_property('positive_bounds_extension', unreal.Vector(*bounds_ext))
    # 반드시 위아래 대칭: 머티리얼의 ObjectPositionWS 는 바운드 중심이라, 비대칭이면
    # 덩어리가 그 어긋난 중심 기준으로 커지며 아래로 밀려 내려간다 (2차 리뷰 버그)
    sm.set_editor_property('negative_bounds_extension', unreal.Vector(*bounds_ext))
    eal.save_loaded_asset(sm)
    say('mesh %s outcome=%s' % (path, outcome))
    return sm


def build_puffs(name='SM_SOFlarePuffs', n=14, seed=7, bounds=(400, 400, 400)):
    rnd = random.Random(seed)
    dm = unreal.DynamicMesh()
    opts = unreal.GeometryScriptPrimitiveOptions()
    for i in range(n):
        col = lc((i + 0.5) / n, rnd.random(), rnd.random(), rnd.random())
        append_piece(dm, lambda m: GS.GeometryScript_Primitives.append_sphere_lat_long(
            m, opts, unreal.Transform(), 10.0, 5, 7, unreal.GeometryScriptPrimitiveOriginMode.CENTER), col)
    GS.GeometryScript_Normals.set_per_face_normals(dm)  # 각진 저폴리 음영
    return save_mesh(dm, name, bounds)


def build_sparks(n=28):
    rnd = random.Random(11)
    dm = unreal.DynamicMesh()
    opts = unreal.GeometryScriptPrimitiveOptions()
    for i in range(n):
        col = lc((i + 0.5) / n, rnd.random(), rnd.random(), rnd.random())
        append_piece(dm, lambda m: GS.GeometryScript_Primitives.append_box(
            m, opts, unreal.Transform(), 1.6, 1.6, 1.6, 0, 0, 0, unreal.GeometryScriptPrimitiveOriginMode.CENTER), col)
    return save_mesh(dm, 'SM_SOFlareSparks', (250, 250, 150))


# ------------------------------------------------------------------ 머티리얼 그래프 도우미
class G:
    def __init__(self, m):
        self.m = m
        self.n = 0

    def e(self, cls, **props):
        self.n += 1
        x = MEL.create_material_expression(self.m, cls, -300 * (self.n % 8) - 300, 150 * (self.n // 8))
        for k, v in props.items():
            x.set_editor_property(k, v)
        return x

    def link(self, src, dst, pin):
        if isinstance(src, tuple):
            MEL.connect_material_expressions(src[0], src[1], dst, pin)
        else:
            MEL.connect_material_expressions(src, '', dst, pin)

    def k(self, v):
        return self.e(unreal.MaterialExpressionConstant, r=float(v))

    def v3(self, x, y, z):
        return self.e(unreal.MaterialExpressionConstant3Vector, constant=unreal.LinearColor(x, y, z, 1))

    def bin(self, cls, a, b):
        x = self.e(cls)
        for pin, v, cname in (('A', a, 'const_a'), ('B', b, 'const_b')):
            if isinstance(v, (int, float)):
                x.set_editor_property(cname, float(v))
            else:
                self.link(v, x, pin)
        return x

    def mul(self, a, b): return self.bin(unreal.MaterialExpressionMultiply, a, b)
    def add(self, a, b): return self.bin(unreal.MaterialExpressionAdd, a, b)
    def sub(self, a, b): return self.bin(unreal.MaterialExpressionSubtract, a, b)

    def un(self, cls, a, pin='', **props):
        x = self.e(cls, **props)
        self.link(a, x, pin)
        return x

    def frac(self, a): return self.un(unreal.MaterialExpressionFrac, a)
    def om(self, a): return self.un(unreal.MaterialExpressionOneMinus, a)
    def sat(self, a): return self.un(unreal.MaterialExpressionSaturate, a)
    def sin_half(self, a): return self.un(unreal.MaterialExpressionSine, a, period=2.0)  # sin(pi*a)
    def sin(self, a, period): return self.un(unreal.MaterialExpressionSine, a, period=period)
    def norm(self, a): return self.un(unreal.MaterialExpressionNormalize, a, 'VectorInput')

    def append(self, a, b):
        x = self.e(unreal.MaterialExpressionAppendVector)
        self.link(a, x, 'A')
        self.link(b, x, 'B')
        return x

    def lerp(self, a, b, alpha):
        x = self.e(unreal.MaterialExpressionLinearInterpolate)
        for pin, v, cname in (('A', a, 'const_a'), ('B', b, 'const_b')):
            if isinstance(v, (int, float)):
                x.set_editor_property(cname, float(v))
            else:
                self.link(v, x, pin)
        self.link(alpha, x, 'Alpha')
        return x

    def out(self, src, prop):
        if isinstance(src, tuple):
            MEL.connect_material_property(src[0], src[1], prop)
        else:
            MEL.connect_material_property(src, '', prop)


def new_material(name, unlit, blend=None, domain=None):
    path = DIR + '/' + name
    if eal.does_asset_exist(path):
        # 참조가 끊기지 않도록 지우지 않고 노드만 비운 뒤 다시 그린다
        m = unreal.load_asset(path)
        MEL.delete_all_material_expressions(m)
    else:
        m = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    if unlit:
        m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    if blend is not None:
        m.set_editor_property('blend_mode', blend)
    if domain is not None:
        m.set_editor_property('material_domain', domain)
    return m, G(m)


def finish(m):
    MEL.recompile_material(m)
    eal.save_loaded_asset(m)
    say('material ' + m.get_path_name())
    return m


def puff_motion(g, rate, height, spread, wind, size, clock=None):
    """덩어리 하나의 위상 t(0~1) 와 WPO. 위로 감속 상승 + 랜덤 퍼짐 + 바람 + sin 모양으로 커졌다 줄어듦
    clock: 시간 노드 (없으면 Time)"""
    vc = g.e(unreal.MaterialExpressionVertexColor)
    t = g.frac(g.add(g.mul(clock or g.e(unreal.MaterialExpressionTime), rate), (vc, 'R')))
    o = g.om(t)
    up = g.mul(g.v3(0, 0, 1), g.mul(g.om(g.mul(o, o)), height))           # h = H(1-(1-t)^2)
    rxy = g.mul(g.sub(g.append((vc, 'G'), (vc, 'B')), 0.5), 2.0)
    rnd3 = g.append(rxy, g.k(0))
    drift = g.mul(rnd3, g.mul(t, spread))
    blow = g.mul(g.v3(1, 0, 0), g.mul(g.mul(t, t), wind))
    s = g.mul(g.sin_half(g.add(g.mul(t, 0.9), 0.1)), size)                 # 처음부터 약간 보이게 0.1 오프셋
    local = g.sub(g.e(unreal.MaterialExpressionWorldPosition), g.e(unreal.MaterialExpressionObjectPositionWS))
    grow = g.mul(local, g.sub(s, 1.0))
    wpo = g.add(g.add(g.add(up, drift), blow), grow)
    return t, wpo


SMOKE = dict(rate=1 / 5.0, height=650, spread=80, wind=140, size=4.4)


def smoke_look(g, t):
    # 붉은 기가 도는 회색 연기 (1차 리뷰: 주황 공처럼 보여 채도와 자체 발광을 낮춤)
    base = g.lerp(g.v3(0.80, 0.36, 0.36), g.v3(0.72, 0.66, 0.66), g.sat(g.mul(t, 1.4)))
    g.out(base, unreal.MaterialProperty.MP_BASE_COLOR)
    glow = g.mul(g.v3(1.2, 0.15, 0.1), g.sat(g.sub(1.0, g.mul(t, 7.0))))
    g.out(glow, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    g.out(g.k(0.9), unreal.MaterialProperty.MP_ROUGHNESS)


def build_smoke_mat():
    m, g = new_material('M_SOFlarePuffSmoke', unlit=False)
    # 덩어리가 서로 겹치도록 촘촘히 (1차 리뷰: 14개는 따로 노는 공처럼 보였음)
    # 3차 리뷰: 더 높이 -> 5초 동안 약 6.5m 까지. 길어진 만큼 덩어리 수도 늘림(SMOKE_PUFFS)
    t, wpo = puff_motion(g, **SMOKE)
    g.out(wpo, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    smoke_look(g, t)
    return finish(m)


def build_trail_smoke_mat(mpc, tex):
    """시퀀스용 연기: 덩어리가 '태어난 순간의 조명탄 끝'에 남아서 올라간다 (4차 리뷰: 손을 흔들면 연기 기둥이 통째로 따라 움직였음).
    시간은 Time 대신 MPC SeqTime(시퀀스가 키로 넣음)을 써서 스크럽해도 같은 모습이 나온다.
    이 머티리얼을 쓰는 액터는 회전 없이 궤적 기준점(flare_trail)에 놓는다"""
    m, g = new_material('M_SOFlareTrailSmoke', unlit=False)
    clock = g.e(unreal.MaterialExpressionCollectionParameter, collection=mpc, parameter_name=FT.TRAIL_PARAM)
    t, wpo = puff_motion(g, clock=clock, **SMOKE)
    birth = g.sub(clock, g.mul(t, 1.0 / SMOKE['rate']))
    n = float(FT.TRAIL_SAMPLES)
    u = g.add(g.mul(g.sat(g.mul(birth, 1.0 / FT.TRAIL_SECONDS)), (n - 1) / n), 0.5 / n)
    smp = g.e(unreal.MaterialExpressionTextureSample, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    g.link(g.append(u, g.k(0.5)), smp, 'UVs')
    trail = g.mul(g.sub((smp, 'RGB'), 0.5), 2.0 * FT.TRAIL_RANGE)
    g.out(g.add(wpo, trail), unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    smoke_look(g, t)
    return finish(m)


def build_flame_mat():
    m, g = new_material('M_SOFlarePuffFlame', unlit=True)
    t, wpo = puff_motion(g, rate=4.0, height=16, spread=7, wind=4, size=0.9)
    g.out(wpo, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    col = g.lerp(g.v3(14, 9, 7), g.v3(10, 0.7, 0.25), g.sat(g.mul(t, 2.5)))  # 흰-분홍 -> 붉은
    g.out(col, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(m)


def build_spark_mat():
    m, g = new_material('M_SOFlareSparkFX', unlit=True)
    life = 0.75
    vc = g.e(unreal.MaterialExpressionVertexColor)
    t = g.frac(g.add(g.mul(g.e(unreal.MaterialExpressionTime), 1 / life), (vc, 'R')))
    tau = g.mul(t, life)
    xy = g.mul(g.sub(g.append((vc, 'G'), (vc, 'B')), 0.5), 2.0)
    d = g.norm(g.append(xy, g.k(1.1)))
    v = g.mul(d, g.add(g.mul((vc, 'A'), 170), 130))
    p = g.add(g.mul(v, tau), g.mul(g.v3(0, 0, -490), g.mul(tau, tau)))
    local = g.sub(g.e(unreal.MaterialExpressionWorldPosition), g.e(unreal.MaterialExpressionObjectPositionWS))
    grow = g.mul(local, g.sub(g.om(t), 1.0))
    g.out(g.add(p, grow), unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    g.out(g.lerp(g.v3(9, 4.5, 1.5), g.v3(5, 0.5, 0.1), t), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(m)


def build_core_mat():
    m, g = new_material('M_SOFlareCore', unlit=True)
    flick = g.add(g.mul(g.mul(g.sin(g.e(unreal.MaterialExpressionTime), 0.11), g.sin(g.e(unreal.MaterialExpressionTime), 0.07)), 0.25), 1.0)
    g.out(g.mul(g.v3(16, 11, 10), flick), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(m)


def build_flicker_mat():
    m, g = new_material('M_SOFlareFlicker', unlit=True, domain=unreal.MaterialDomain.MD_LIGHT_FUNCTION)
    tm = g.e(unreal.MaterialExpressionTime)
    f = g.add(g.mul(g.mul(g.sin(tm, 0.09), g.sin(tm, 0.13)), 0.22), 0.85)
    g.out(f, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(m)


# ------------------------------------------------------------------ 블루프린트
def build_bp(puffs, smoke_puffs, sparks, mats, name='BP_SOFlareHand', smoke=True):
    """smoke=False: 연기 없는 불꽃만 (시퀀스는 연기를 따로 M_SOFlareTrailSmoke 액터로 월드에 둔다)"""
    path = DIR + '/' + name
    sub = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    # 맵에 이미 놓인 액터가 깨지지 않도록, 있으면 지우지 않고 컴포넌트 값만 갱신한다
    bp = unreal.load_asset(path) if eal.does_asset_exist(path) else None
    if not bp:
        fac = unreal.BlueprintFactory()
        fac.set_editor_property('parent_class', unreal.Actor)
        bp = tools.create_asset(name, DIR, None, fac)
    handles = sub.k2_gather_subobject_data_for_blueprint(bp)
    root = handles[0]
    existing = {str(lib.get_variable_name(lib.get_data(h))): lib.get_object(lib.get_data(h)) for h in handles}

    def add(cls, label):
        if label in existing:
            return existing[label]
        h, fail = sub.add_new_subobject(unreal.AddNewSubobjectParams(parent_handle=root, new_class=cls, blueprint_context=bp))
        sub.rename_subobject(h, unreal.Text(label))
        return lib.get_object(lib.get_data(h))

    def mesh(label, sm, mat, scale=1.0, loc=(0, 0, 0)):
        c = add(unreal.StaticMeshComponent, label)
        c.set_editor_property('static_mesh', sm)
        c.set_material(0, mat)
        c.set_editor_property('relative_scale3d', unreal.Vector(scale, scale, scale))
        c.set_editor_property('relative_location', unreal.Vector(*loc))
        c.set_editor_property('cast_shadow', False)
        c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        return c

    mesh('Core', unreal.load_asset('/Engine/BasicShapes/Sphere'), mats['core'], 0.07)
    mesh('Flame', puffs, mats['flame'])
    if smoke:
        mesh('Smoke', smoke_puffs, mats['smoke'], loc=(0, 0, 6))
    mesh('Sparks', sparks, mats['spark'])
    light = add(unreal.PointLightComponent, 'FlareLight')
    light.set_editor_property('intensity_units', unreal.LightUnits.CANDELAS)
    # 1차 리뷰: 3000cd / 7m 는 옥상 전체와 먼 벽까지 붉게 물들였음
    light.set_editor_property('intensity', 700.0)
    light.set_editor_property('attenuation_radius', 420.0)
    light.set_editor_property('light_color', unreal.Color(r=255, g=40, b=25, a=255))
    light.set_editor_property('cast_shadows', False)
    light.set_editor_property('light_function_material', mats['flicker'])
    light.set_editor_property('relative_location', unreal.Vector(0, 0, 10))
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    eal.save_loaded_asset(bp)
    say('blueprint ' + path)
    return bp


try:
    puffs = build_puffs()
    smoke_puffs = build_puffs('SM_SOFlareSmokePuffs', 40, 13, bounds=(700, 700, 900))
    sparks = build_sparks()
    mpc = FT.ensure_mpc()
    tex = unreal.load_asset(FT.TRAIL_TEX) if eal.does_asset_exist(FT.TRAIL_TEX) else FT.import_trail([(0, 0, 0)] * FT.TRAIL_SAMPLES)
    build_trail_smoke_mat(mpc, tex)
    mats = {'smoke': build_smoke_mat(), 'flame': build_flame_mat(), 'spark': build_spark_mat(),
            'core': build_core_mat(), 'flicker': build_flicker_mat()}
    for sm, key in ((puffs, 'flame'), (smoke_puffs, 'smoke'), (sparks, 'spark')):
        sm.set_material(0, mats[key])
        eal.save_loaded_asset(sm)
    build_bp(puffs, smoke_puffs, sparks, mats)
    build_bp(puffs, smoke_puffs, sparks, mats, name='BP_SOFlareHandFire', smoke=False)
    say('done')
except Exception as e:
    import traceback
    say('FAILED: %s\n%s' % (e, traceback.format_exc()))
    raise
finally:
    out = os.environ.get('CINE_LOG')
    if out:
        open(out, 'w', encoding='utf-8').write('\n'.join(log))
