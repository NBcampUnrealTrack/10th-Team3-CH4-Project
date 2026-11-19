"""바람·돌풍·파도 연출용 저폴리 메시와 머티리얼 (ASOHazardFX 가 쓴다).

- SM_SOWindRibbon_0..2 : 바람결 리본 (길이 방향 = +X, 600cm). 중심선만 있는 얇은 띠이고
  머티리얼이 카메라 쪽으로 펼친다 (월드 UI 처럼 항상 얼굴을 보이는 선).
  정점 색 RGB = 중심선 접선(로컬, *0.5+0.5), A = 길이 비율 U(0..1). 정점 법선 Z = 띠의 어느 쪽인지(+1/-1)
- M_SOWindRibbon : Unlit / Translucent / 양면. 인스턴스 커스텀 데이터
  0 SpawnTime, 1 Life, 2 WidthMul, 3 Alpha, 4..6 Velocity(월드 cm/s)
  파라미터 Now(초) 는 C++ 이 매 프레임 넣는다. 머리→꼬리 순으로 그려졌다가 지워지며(고스트 오브 쓰시마식 바람결),
  Velocity 로 바람을 따라 흘러간다.
- SM_SOWindDust / SM_SOWindPaper : 돌풍 때 날리는 먼지 조각, 종잇조각 (M_SOPropVC)
- SM_SOWaveCrest : 파도 마루 한 토막 (폭 Y 2000, 진행 방향 +X, 마루 꼭대기 = 원점)
- SM_SOSprayChunk : 물보라 덩어리

실행 (에디터를 닫고):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/FX/BuildHazardFX.py
    -EnablePlugins=PythonScriptPlugin,GeometryScripting -unattended -nop4 -nosplash -nullrhi
같은 이름 에셋은 지우지 않고 내용만 덮어쓴다.
"""
import math
import unreal

DIR = '/Game/Stick_On/FX/Hazard'
PROP_MAT = '/Game/Stick_On/Meshes/Items/M_SOPropVC'  # BuildProps.py 가 만든 정점 색 머티리얼
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
P = unreal.GeometryScript_Primitives
CENTER = unreal.GeometryScriptPrimitiveOriginMode.CENTER
BASE = unreal.GeometryScriptPrimitiveOriginMode.BASE
log = []


def say(m):
    log.append(str(m))
    unreal.log('[HazardFX] ' + str(m))


def srgb_inv(v):
    """정적 메시가 정점 색을 sRGB 로 저장하므로, 셰이더에서 v 가 나오도록 미리 역변환"""
    v = min(1.0, max(0.0, v))
    return ((v + 0.055) / 1.055) ** 2.4 if v > 0.04045 else v / 12.92


def col(hexrgb):
    r, g, b = ((hexrgb >> 16) & 255) / 255, ((hexrgb >> 8) & 255) / 255, (hexrgb & 255) / 255
    return unreal.LinearColor(srgb_inv(r), srgb_inv(g), srgb_inv(b), 0.0)


def xf(loc=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1)):
    """rot = (roll, pitch, yaw)"""
    return unreal.Transform(location=unreal.Vector(*loc), rotation=unreal.Rotator(roll=rot[0], pitch=rot[1], yaw=rot[2]),
                            scale=unreal.Vector(*scale))


def save_mesh(dm, name, bounds_ext=None, collision=False, material=None, flat=True):
    if flat:
        unreal.GeometryScript_Normals.set_per_face_normals(dm)
    path = DIR + '/' + name
    if eal.does_asset_exist(path):
        sm = unreal.load_asset(path)
        copts = unreal.GeometryScriptCopyMeshToAssetOptions()
        copts.set_editor_property('enable_recompute_normals', False)
        copts.set_editor_property('enable_remove_degenerates', False) if hasattr(copts, 'enable_remove_degenerates') else None
        outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dm, sm, copts, unreal.GeometryScriptMeshWriteLOD())
    else:
        opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
        opts.set_editor_property('enable_recompute_normals', False)
        opts.set_editor_property('enable_collision', collision)
        sm, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opts)
    sm = unreal.load_asset(path)
    if bounds_ext:
        sm.set_editor_property('positive_bounds_extension', unreal.Vector(*bounds_ext))
        sm.set_editor_property('negative_bounds_extension', unreal.Vector(*bounds_ext))
    if material:
        sm.set_material(0, material)
    eal.save_loaded_asset(sm)
    b = sm.get_bounds()
    say('mesh %s origin=(%.0f,%.0f,%.0f) ext=(%.0f,%.0f,%.0f)' % (
        path, b.origin.x, b.origin.y, b.origin.z, b.box_extent.x, b.box_extent.y, b.box_extent.z))
    return sm


def append_colored(dm, build, color):
    piece = unreal.DynamicMesh()
    build(piece)
    unreal.GeometryScript_VertexColors.set_mesh_constant_vertex_color(piece, color, unreal.GeometryScriptColorFlags())
    unreal.GeometryScript_MeshEdits.append_mesh(dm, piece, unreal.Transform())


# ------------------------------------------------------------------ 바람결 리본
RIBBON_LEN = 600.0


def ribbon_paths():
    """세 가지 중심선 (점 목록). 길이 방향 +X, 원점 근처에서 시작"""
    L = RIBBON_LEN
    paths = []
    # 0: 완만한 S 자
    pts = []
    for i in range(15):
        t = i / 14
        pts.append((t * L, 45 * math.sin(t * 2 * math.pi), 18 * math.sin(t * math.pi)))
    paths.append(pts)
    # 1: 쭉 가다가 끝에서 위로 한 바퀴 말린다 (세로 고리)
    pts = []
    for i in range(10):
        t = i / 9
        pts.append((t * L * 0.72, 25 * math.sin(t * math.pi), 0))
    x0, r = L * 0.72, 38.0
    for i in range(1, 11):
        a = i / 10 * 2 * math.pi * 0.9
        pts.append((x0 + r * math.sin(a), 25 * math.sin(math.pi) + i * 2.5, r - r * math.cos(a)))
    paths.append(pts)
    # 2: 옆으로 휘는 긴 호 + 살짝 오르내림
    pts = []
    for i in range(13):
        t = i / 12
        pts.append((t * L, 70 * t * t, 22 * math.sin(t * 2 * math.pi + 0.6)))
    paths.append(pts)
    return paths


def build_ribbon(name, pts, mat):
    dm = unreal.DynamicMesh()
    ME = unreal.GeometryScript_MeshEdits
    n = len(pts)
    seg = [0.0]
    for i in range(1, n):
        seg.append(seg[-1] + math.dist(pts[i], pts[i - 1]))
    total = seg[-1]
    verts, colors, normals = [], [], []
    for i, p in enumerate(pts):
        a = pts[max(0, i - 1)]
        b = pts[min(n - 1, i + 1)]
        t = (b[0] - a[0], b[1] - a[1], b[2] - a[2])
        tl = math.sqrt(sum(c * c for c in t)) or 1.0
        t = tuple(c / tl for c in t)
        # 바닥 두께 (퇴화 삼각형이 빌드에서 지워지지 않게): 접선과 수직인 아무 축으로 0.4cm
        side = (-t[1], t[0], 0.0) if abs(t[2]) < 0.9 else (1.0, 0.0, 0.0)
        sl = math.sqrt(sum(c * c for c in side)) or 1.0
        side = tuple(c / sl * 0.4 for c in side)
        u = seg[i] / total
        c = unreal.LinearColor(srgb_inv(t[0] * 0.5 + 0.5), srgb_inv(t[1] * 0.5 + 0.5), srgb_inv(t[2] * 0.5 + 0.5), srgb_inv(u))
        for s in (1.0, -1.0):
            verts.append(unreal.Vector(p[0] + side[0] * s, p[1] + side[1] * s, p[2] + side[2] * s))
            colors.append(c)
            normals.append(unreal.Vector(0, 0, s))
    GL = unreal.GeometryScript_List
    vl = GL.convert_array_to_vector_list(verts)
    dm, ids = ME.add_vertices_to_mesh(dm, vl)
    tris = []
    for i in range(n - 1):
        a, b, c_, d = 2 * i, 2 * i + 1, 2 * i + 2, 2 * i + 3
        tris += [unreal.IntVector(a, b, c_), unreal.IntVector(b, d, c_)]
    tl_ = GL.convert_array_to_triangle_list(tris)
    ME.add_triangles_to_mesh(dm, tl_)
    cl = GL.convert_array_to_color_list(colors)
    unreal.GeometryScript_VertexColors.set_mesh_per_vertex_colors(dm, cl)
    nl = GL.convert_array_to_vector_list(normals)
    unreal.GeometryScript_Normals.set_mesh_per_vertex_normals(dm, nl)
    # 카메라 쪽으로 펼쳐지는 폭(최대 ~15cm)과 흘러가는 거리는 바운드 밖이라 넉넉히
    return save_mesh(dm, name, bounds_ext=(60, 60, 60), material=mat, flat=False)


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
    def div(self, a, b): return self.bin(unreal.MaterialExpressionDivide, a, b)

    def un(self, cls, a, pin='', **props):
        x = self.e(cls, **props)
        self.link(a, x, pin)
        return x

    def sat(self, a): return self.un(unreal.MaterialExpressionSaturate, a)
    def norm(self, a): return self.un(unreal.MaterialExpressionNormalize, a, 'VectorInput')

    def mask(self, a, r=False, g=False, b=False, al=False):
        x = self.e(unreal.MaterialExpressionComponentMask, r=r, g=g, b=b, a=al)
        self.link(a, x, '')
        return x

    def append(self, a, b):
        x = self.e(unreal.MaterialExpressionAppendVector)
        self.link(a, x, 'A')
        self.link(b, x, 'B')
        return x

    def cross(self, a, b):
        x = self.e(unreal.MaterialExpressionCrossProduct)
        self.link(a, x, 'A')
        self.link(b, x, 'B')
        return x

    def param(self, name, v):
        return self.e(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=float(v))

    def custom(self, i, default=0.0):
        return self.e(unreal.MaterialExpressionPerInstanceCustomData, data_index=i, const_default_value=float(default))

    def out(self, src, prop):
        if isinstance(src, tuple):
            MEL.connect_material_property(src[0], src[1], prop)
        else:
            MEL.connect_material_property(src, '', prop)


def new_material(name):
    path = DIR + '/' + name
    if eal.does_asset_exist(path):
        m = unreal.load_asset(path)
        MEL.delete_all_material_expressions(m)
    else:
        m = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    return m, G(m)


def build_ribbon_mat():
    m, g = new_material('M_SOWindRibbon')
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('used_with_instanced_static_meshes', True)

    now = g.param('Now', 0.0)
    spawn, life, wmul, alpha = g.custom(0), g.custom(1, 1.0), g.custom(2, 1.0), g.custom(3, 1.0)
    vel = g.append(g.append(g.custom(4), g.custom(5)), g.custom(6))
    age = g.bin(unreal.MaterialExpressionMax, g.sub(now, spawn), 0.0)
    phase = g.sat(g.div(age, life))

    vc = g.e(unreal.MaterialExpressionVertexColor)
    u = (vc, 'A')  # 정점 색 노드 기본 출력은 RGB 라 알파는 A 핀에서
    t_local = g.sub(g.mul(g.mask(vc, r=True, g=True, b=True), 2.0), 1.0)
    trans = g.e(unreal.MaterialExpressionTransform, transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    g.link(t_local, trans, '')
    t_world = g.norm(trans)

    cam = g.e(unreal.MaterialExpressionCameraPositionWS)
    wpos = g.e(unreal.MaterialExpressionWorldPosition,
               world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    to_cam = g.norm(g.sub(cam, wpos))
    side = g.norm(g.cross(t_world, to_cam))
    sign = g.mask(g.e(unreal.MaterialExpressionVertexNormalWS), b=True)
    taper = g.add(0.3, g.mul(g.un(unreal.MaterialExpressionSine, u, '', period=2.0), 0.7))  # sin(pi*U)
    width = g.mul(g.mul(g.param('Width', 6.0), wmul), taper)
    wpo = g.add(g.mul(side, g.mul(sign, width)), g.mul(vel, age))
    g.out(wpo, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

    # 머리가 길이를 따라 나아가고 꼬리가 뒤따라 지운다
    head = g.mul(phase, 1.55)
    tail = g.sub(head, 0.55)
    win = g.mul(g.sat(g.div(g.sub(u, tail), 0.12)), g.sat(g.div(g.sub(head, u), 0.04)))
    op = g.mul(g.mul(win, alpha), g.param('Opacity', 0.75))
    g.out(op, unreal.MaterialProperty.MP_OPACITY)
    color = g.e(unreal.MaterialExpressionVectorParameter, parameter_name='Color', default_value=unreal.LinearColor(1.0, 1.0, 1.0, 1))
    g.out(g.mul(color, g.param('Brightness', 1.4)), unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    MEL.recompile_material(m)
    eal.save_loaded_asset(m)
    say('material ' + m.get_path_name())
    return m


# ------------------------------------------------------------------ 돌풍 조각
def build_dust(prop_mat):
    dm = unreal.DynamicMesh()
    opts = unreal.GeometryScriptPrimitiveOptions()
    append_colored(dm, lambda m: P.append_cone(m, opts, xf(), 4.0, 0.0, 6.0, 3, 0, True, CENTER), col(0xC9B48E))
    save_mesh(dm, 'SM_SOWindDust', material=prop_mat)
    dm = unreal.DynamicMesh()
    append_colored(dm, lambda m: P.append_box(m, opts, xf(), 9, 7, 0.6, 0, 0, 0, CENTER), col(0xF1EEE6))
    append_colored(dm, lambda m: P.append_box(m, opts, xf((0, 0, 0.1)), 6, 0.8, 0.7, 0, 0, 0, CENTER), col(0x8A8A8A))  # 글씨 줄
    save_mesh(dm, 'SM_SOWindPaper', material=prop_mat)


# ------------------------------------------------------------------ 파도 마루
CREST_WIDTH = 2000.0


def extrude_profile(dm, pts, width, color, opts):
    """(x, z) 단면을 Y 로 width 만큼 밀어낸다 (Y 중심 0)"""
    poly = [unreal.Vector2D(x, z) for x, z in reversed(pts)]  # 시계 방향으로 적었으니 뒤집어 반시계로
    # 다각형은 로컬 XY, 밀어내기는 +Z. roll -90: 로컬 Y→월드 Z, 로컬 Z→월드 -Y
    append_colored(dm, lambda m: P.append_simple_extrude_polygon(m, opts, xf((0, width / 2, 0), (-90, 0, 0)), poly, width, 0, True, BASE),
                   color)


def build_crest(prop_mat):
    dm = unreal.DynamicMesh()
    opts = unreal.GeometryScriptPrimitiveOptions()
    # 아래로 길게 내려 수면 아래까지 닿게 한다 (물 밖으로 뜬 판처럼 보이지 않게)
    body = [(-1100, -1500), (-1100, -320), (-600, -190), (-260, -80), (-70, -12), (0, 0), (75, -18), (118, -62), (100, -118), (45, -160), (30, -320), (30, -1500)]
    extrude_profile(dm, body, CREST_WIDTH, col(0x2F86A6), opts)
    back = [(-1100, -322), (-1100, -250), (-600, -150), (-300, -72), (-240, -86), (-600, -196)]
    extrude_profile(dm, back, CREST_WIDTH + 4, col(0x4FA6C2), opts)
    # 거품 띠: 마루 꼭대기와 앞으로 말린 입술을 덮는다 (톱니 모양은 토막마다 조금씩 다르게)
    for i in range(8):
        y0 = -CREST_WIDTH / 2 + i * CREST_WIDTH / 8
        w = CREST_WIDTH / 8 + 6
        dx = (i * 37) % 50 - 25
        foam = [(-330 + dx, -86), (-80, 6), (10, 16), (92, -6), (128, -60), (110, -76), (78, -32), (5, -10), (-90, -24), (-330 + dx, -98)]
        poly = [unreal.Vector2D(x, z) for x, z in reversed(foam)]
        append_colored(dm, lambda m, poly=poly, y0=y0, w=w: P.append_simple_extrude_polygon(
            m, opts, xf((0, y0 + w, 0), (-90, 0, 0)), poly, w, 0, True, BASE), col(0xF4F8FA))
    return save_mesh(dm, 'SM_SOWaveCrest', material=prop_mat)


def build_spray(prop_mat):
    dm = unreal.DynamicMesh()
    opts = unreal.GeometryScriptPrimitiveOptions()
    append_colored(dm, lambda m: P.append_sphere_lat_long(m, opts, xf(), 6.0, 3, 4, CENTER), col(0xEAF6FA))
    return save_mesh(dm, 'SM_SOSprayChunk', material=prop_mat)


def dump_directors():
    """맵의 바람/파도 감독 방향 확인용 (로그만)"""
    try:
        unreal.EditorLoadingAndSavingUtils.load_map('/Game/Stick_On/Maps/L_StickOnCity')
        for a in unreal.EditorLevelLibrary.get_all_level_actors():
            n = a.get_class().get_name()
            if 'Director' in n or 'WaterRise' in n or 'WaterCurrent' in n:
                say('%s %s rot=%s fwd=%s' % (n, a.get_actor_location(), a.get_actor_rotation(), a.get_actor_forward_vector()))
    except Exception as e:
        say('dump failed %s' % e)


if not eal.does_directory_exist(DIR):
    eal.make_directory(DIR)
PROP = unreal.load_asset(PROP_MAT)
# 인스턴스 메시(ISM)로 그리므로 사용 플래그가 꺼져 있으면 게임에서 기본 회색 머티리얼로 바뀐다
if not PROP.get_editor_property('used_with_instanced_static_meshes'):
    PROP.set_editor_property('used_with_instanced_static_meshes', True)
    MEL.recompile_material(PROP)
    eal.save_loaded_asset(PROP)
    say('M_SOPropVC: used_with_instanced_static_meshes on')
RMAT = build_ribbon_mat()
for i, pts in enumerate(ribbon_paths()):
    build_ribbon('SM_SOWindRibbon_%d' % i, pts, RMAT)
build_dust(PROP)
build_crest(PROP)
build_spray(PROP)
dump_directors()

out = unreal.Paths.project_saved_dir() + 'BuildHazardFX_log.txt'
with open(out, 'w', encoding='utf-8') as fh:
    fh.write('\n'.join(log))
