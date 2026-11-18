"""저폴리 소품 메시 (Geometry Script). 색은 정점 색, 나뭇결은 머티리얼이 만든다.

- M_SOPropVC        : 정점 색 머티리얼. 정점 알파 = 나뭇결 세기 (0 이면 무늬 없음)
- SM_SOPlank_Short  : 짧은 판자 120 x 30 x 5 cm (밝은 소나무색)
- SM_SOPlank_Long   : 긴 판자 240 x 30 x 5 cm (짙은 갈색)
  판자는 길이 방향 = X, 중심이 원점 (BP_Plank 의 Cube 와 같은 배치). 박스 단순 충돌
- SM_SONailBox      : 못 상자 (주울 수 있는 못 아이템)
- SM_SOBondBottle   : 본드 병 (주울 수 있는 본드 아이템)
- SM_SOBackpack     : 배낭 (등판 = +X). BP_Backpack 메시 교체, 시작 옥상 스폰 행 2개 추가
  줍기 아이템은 바닥이 원점 아래 5cm (스폰 지점이 바닥보다 5~10cm 위에 있다)
- SM_SOPipeStand    : 매달리기용 옥상 관 (높이 300, 'Pipe' 태그는 맵 배치 쪽에서)
- SM_SOShovel       : 인트로 첫 컷 삽 (Cinematics/Props). 손잡이 끝이 원점, 자루는 -Z 로 내려간다
- BP_Plank 의 MeshVariants = [짧은, 긴] (스폰될 때 서버가 고른다), BP_Nail / BP_Bond 메시 교체

실행 (에디터를 닫고):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Props/BuildProps.py
    -EnablePlugins=PythonScriptPlugin,GeometryScripting -unattended -nop4 -nosplash -nullrhi
같은 이름 에셋이 있으면 지우지 않고 내용만 덮어써서 BP 참조가 유지된다.
"""
import json
import unreal

ITEM_DIR = '/Game/Stick_On/Meshes/Items'
CINE_DIR = '/Game/Stick_On/Cinematics/Props'
MAT_NAME = 'M_SOPropVC'
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
P = unreal.GeometryScript_Primitives
CENTER = unreal.GeometryScriptPrimitiveOriginMode.CENTER
BASE = unreal.GeometryScriptPrimitiveOriginMode.BASE
log = []


def say(m):
    log.append(str(m))
    unreal.log('[Props] ' + str(m))


def srgb_inv(v):
    """정적 메시가 정점 색을 sRGB 로 저장하므로 미리 역변환"""
    return ((v + 0.055) / 1.055) ** 2.4 if v > 0.04045 else v / 12.92


def col(hexrgb, grain=0.0):
    r, g, b = ((hexrgb >> 16) & 255) / 255, ((hexrgb >> 8) & 255) / 255, (hexrgb & 255) / 255
    return unreal.LinearColor(srgb_inv(r), srgb_inv(g), srgb_inv(b), grain)


def xf(loc=(0, 0, 0), rot=(0, 0, 0)):
    """rot = (roll, pitch, yaw)"""
    return unreal.Transform(location=unreal.Vector(*loc), rotation=unreal.Rotator(roll=rot[0], pitch=rot[1], yaw=rot[2]))


class Mesh:
    def __init__(self):
        self.dm = unreal.DynamicMesh()
        self.opts = unreal.GeometryScriptPrimitiveOptions()

    def _add(self, build, color):
        piece = unreal.DynamicMesh()
        build(piece)
        unreal.GeometryScript_VertexColors.set_mesh_constant_vertex_color(piece, color, unreal.GeometryScriptColorFlags())
        unreal.GeometryScript_MeshEdits.append_mesh(self.dm, piece, unreal.Transform())

    def box(self, size, color, loc=(0, 0, 0), rot=(0, 0, 0)):
        self._add(lambda m: P.append_box(m, self.opts, xf(loc, rot), size[0], size[1], size[2], 0, 0, 0, CENTER), color)

    def cyl(self, radius, height, color, loc=(0, 0, 0), rot=(0, 0, 0), steps=10):
        """loc = 아래 원 중심, 로컬 +Z 로 height"""
        self._add(lambda m: P.append_cylinder(m, self.opts, xf(loc, rot), radius, height, steps, 0, True, BASE), color)

    def cone(self, r0, r1, height, color, loc=(0, 0, 0), rot=(0, 0, 0), steps=10):
        self._add(lambda m: P.append_cone(m, self.opts, xf(loc, rot), r0, r1, height, steps, 0, True, BASE), color)

    def save(self, folder, name, collision=True):
        unreal.GeometryScript_Normals.set_per_face_normals(self.dm)  # 각진 저폴리 음영
        path = folder + '/' + name
        if eal.does_asset_exist(path):
            sm = unreal.load_asset(path)
            copts = unreal.GeometryScriptCopyMeshToAssetOptions()
            copts.set_editor_property('enable_recompute_normals', False)
            outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(
                self.dm, sm, copts, unreal.GeometryScriptMeshWriteLOD())
        else:
            opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
            opts.set_editor_property('enable_recompute_normals', False)
            opts.set_editor_property('enable_collision', False)
            sm, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(self.dm, path, opts)
        sm = unreal.load_asset(path)
        # 단순 충돌 = 메시 바운드 박스 하나 (커맨드렛에는 StaticMeshEditorSubsystem 이 없어 Geometry Script 로 넣는다)
        copts = unreal.GeometryScriptCollisionFromMeshOptions()
        copts.set_editor_property('emit_transaction', False)
        copts.set_editor_property('method', unreal.GeometryScriptCollisionGenerationMethod.ALIGNED_BOXES)
        box = unreal.DynamicMesh()
        if collision:
            bb = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(self.dm)
            c = (bb.min + bb.max) * 0.5
            d = bb.max - bb.min
            P.append_box(box, self.opts, xf((c.x, c.y, c.z)), d.x, d.y, d.z, 0, 0, 0, CENTER)
        unreal.GeometryScript_Collision.set_static_mesh_collision_from_mesh(box, sm, copts)
        sm.set_material(0, MAT)
        eal.save_loaded_asset(sm)
        b = sm.get_bounds()
        say('mesh %s outcome=%s origin=%s extent=%s' % (path, outcome, b.origin, b.box_extent))
        return sm


# ------------------------------------------------------------------ 머티리얼
def build_material():
    path = ITEM_DIR + '/' + MAT_NAME
    if eal.does_asset_exist(path):
        m = unreal.load_asset(path)
        MEL.delete_all_material_expressions(m)
    else:
        m = tools.create_asset(MAT_NAME, ITEM_DIR, unreal.Material, unreal.MaterialFactoryNew())
    n = [0]

    def e(cls, **props):
        n[0] += 1
        x = MEL.create_material_expression(m, cls, -260 * (n[0] % 6) - 300, 140 * (n[0] // 6))
        for k, v in props.items():
            x.set_editor_property(k, v)
        return x

    def link(src, dst, pin):
        s, sp = src if isinstance(src, tuple) else (src, '')
        MEL.connect_material_expressions(s, sp, dst, pin)

    def bin(cls, a, b):
        x = e(cls)
        for pin, v, cname in (('A', a, 'const_a'), ('B', b, 'const_b')):
            if isinstance(v, (int, float)):
                x.set_editor_property(cname, float(v))
            else:
                link(v, x, pin)
        return x

    def sine(a):
        x = e(unreal.MaterialExpressionSine, period=1.0)
        link(a, x, '')
        return x

    vc = e(unreal.MaterialExpressionVertexColor)
    lp = e(unreal.MaterialExpressionLocalPosition)
    mx = e(unreal.MaterialExpressionComponentMask, r=True, g=False, b=False, a=False)
    link(lp, mx, '')
    my = e(unreal.MaterialExpressionComponentMask, r=False, g=True, b=False, a=False)
    link(lp, my, '')
    # 나뭇결: 너비 방향(Y)으로 줄무늬, 길이 방향(X)으로 천천히 휘어진다
    warp = bin(unreal.MaterialExpressionMultiply, sine(bin(unreal.MaterialExpressionMultiply, mx, 0.006)), 0.7)
    stripes = sine(bin(unreal.MaterialExpressionAdd, bin(unreal.MaterialExpressionMultiply, my, 0.17), warp))
    fine = sine(bin(unreal.MaterialExpressionAdd, bin(unreal.MaterialExpressionMultiply, my, 0.61),
                    bin(unreal.MaterialExpressionMultiply, mx, 0.013)))
    grain = bin(unreal.MaterialExpressionAdd, bin(unreal.MaterialExpressionMultiply, stripes, 0.09),
                bin(unreal.MaterialExpressionMultiply, fine, 0.04))
    grain = bin(unreal.MaterialExpressionAdd, grain, 0.87)  # 0.74 ~ 1.0
    amt = e(unreal.MaterialExpressionLinearInterpolate, const_a=1.0)
    link(grain, amt, 'B')
    link((vc, 'A'), amt, 'Alpha')
    base = bin(unreal.MaterialExpressionMultiply, vc, amt)
    MEL.connect_material_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)
    m.set_editor_property('used_with_instanced_static_meshes', True)  # 바람·파도 연출(ISM)도 이 머티리얼을 쓴다
    rough = e(unreal.MaterialExpressionConstant, r=0.82)
    MEL.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    MEL.recompile_material(m)
    eal.save_loaded_asset(m)
    say('material ' + path)
    return m


# ------------------------------------------------------------------ 판자
def build_plank(name, length, wood):
    mh = Mesh()
    mh.box((length, 30, 5), col(wood, 1.0))
    # 양 끝 마구리 (조금 짙게, 두께 0.6cm 안쪽이라 겹치지 않음)
    end = col(wood - 0x181008 if wood > 0x181008 else wood, 1.0)
    for s in (-1, 1):
        mh.box((0.6, 30.4, 5.4), end, loc=(s * (length / 2 - 0.3), 0, 0))
    return mh.save(ITEM_DIR, name)


# ------------------------------------------------------------------ 못 상자
def build_nail_box():
    mh = Mesh()
    W, D, H = 30, 22, 13
    z0 = -5  # 바닥
    mh.box((W, D, H), col(0xB88A55), loc=(0, 0, z0 + H / 2))
    mh.box((7, D + 0.6, H + 0.6), col(0xC9452F), loc=(8, 0, z0 + H / 2))      # 빨간 띠 (앞뒤 긴 면을 감싼다)
    mh.box((11, D + 0.4, 6), col(0xF3E9D2), loc=(-5, 0, z0 + H / 2 - 0.5))   # 앞뒤 면 흰 라벨
    mh.box((W - 3, D - 3, 0.8), col(0x7A5A35), loc=(0, 0, z0 + H + 0.1))     # 열린 윗면 (속)
    metal, head = col(0xB8BCC2), col(0x8E9399)
    nails = [(-8, -4, 20), (-2, 3, -35), (5, -2, 60), (9, 4, 5), (-10, 5, -70), (1, -6, 110), (7, 6, -15)]
    zt = z0 + H + 0.7
    for x, y, yaw in nails:
        mh.cyl(0.6, 12, metal, loc=(x, y, zt + 0.5), rot=(0, 90, yaw), steps=6)
        mh.cyl(1.4, 0.6, head, loc=(x, y, zt + 0.5), rot=(0, 90, yaw), steps=8)
    return mh.save(ITEM_DIR, 'SM_SONailBox')


# ------------------------------------------------------------------ 본드 병
def build_bond_bottle():
    mh = Mesh()
    z0 = -5
    body = col(0xE0782F)
    mh.cyl(6.5, 20, body, loc=(0, 0, z0), steps=12)
    mh.cyl(6.7, 9, col(0xF3E9D2), loc=(0, 0, z0 + 6), steps=12)               # 라벨
    mh.cyl(6.8, 2.2, col(0x3B2A1E), loc=(0, 0, z0 + 9.4), steps=12)          # 라벨 줄
    mh.cone(6.5, 3.2, 4, body, loc=(0, 0, z0 + 20), steps=12)                # 어깨
    mh.cyl(3.4, 2.5, col(0xC9452F), loc=(0, 0, z0 + 24), steps=10)          # 뚜껑
    mh.cone(2.2, 0.5, 6.5, col(0xC9452F), loc=(0, 0, z0 + 26.5), steps=8)    # 노즐
    return mh.save(ITEM_DIR, 'SM_SOBondBottle')


# ------------------------------------------------------------------ 삽
SHOVEL_LEN = 112  # 손잡이 끝 ~ 날 끝


def build_shovel():
    # 인부가 뭉툭한 저폴리 캐릭터라 실제 삽보다 굵고 날이 크다
    mh = Mesh()
    dark, steel, blade = col(0x2A2522), col(0x5C6168), col(0x7E858C)
    mh.cyl(3.2, 13, dark, loc=(0, 0, -13), steps=10)                         # 손잡이 고무
    mh.cyl(3.6, 2, dark, loc=(0, 0, -2), steps=10)                           # 끝 마개
    mh.cyl(2.7, 80, col(0xC08A4E, 1.0), loc=(0, 0, -92), steps=8)            # 나무 자루
    mh.cone(2.8, 4.0, 12, steel, loc=(0, 0, -104), steps=10)                 # 쇠 목 (아래가 넓다)
    mh.box((30, 2.2, 26), blade, loc=(0, 0, -104 - 13))                      # 날 (면 법선 = Y)
    mh.box((21.2, 2.2, 21.2), blade, loc=(0, 0, -130), rot=(0, 45, 0))       # 뾰족한 끝 (마름모)
    mh.box((31, 3.6, 2.4), steel, loc=(0, 0, -104.5))                        # 날 윗단 (발 디딤)
    return mh.save(CINE_DIR, 'SM_SOShovel', collision=False)


# ------------------------------------------------------------------ 파이프 (매달리기)
def build_pipe():
    """옥상에 세운 굵은 관. 팀원 매달리기(USOHoldingPipeComponent)는 'Pipe' 태그 액터를 잡는다.
    잡고 있으면 바람·파도에 밀리지 않으므로, 판자 다리를 놓는 옥상 끝에 '붙잡을 곳'으로 둔다.
    바닥 중심이 원점, 위로 300cm. 잘 보이게 노란 관 + 어두운 고정 링"""
    mh = Mesh()
    pipe, ring = col(0xE8B83A), col(0x3B3530)
    mh.cyl(9, 300, pipe, steps=12)
    mh.cyl(16, 4, ring, steps=12)                       # 바닥 판
    for z in (90, 190, 290):
        mh.cyl(10.5, 5, ring, loc=(0, 0, z), steps=12)  # 고정 링
    mh.cyl(11, 6, ring, loc=(0, 0, 300), steps=12)       # 윗 마개
    return mh.save(ITEM_DIR, 'SM_SOPipeStand')


# ------------------------------------------------------------------ 배낭
def build_backpack():
    """등판 = +X (멨을 때 캐릭터 등에 닿는 쪽), 앞주머니 = -X. 바닥이 원점 아래 5cm"""
    mh = Mesh()
    D, W, H = 18, 32, 44
    z0 = -5
    body, dark, strap = col(0xD9822B), col(0x8A4E1C), col(0x3A3A3A)
    mh.box((D, W, H), body, loc=(0, 0, z0 + H / 2))
    mh.box((D + 1, W + 1, 4), dark, loc=(0, 0, z0 + 2))                          # 바닥 덧댐
    mh.box((D + 2, W - 2, 12), dark, loc=(-1, 0, z0 + H - 3), rot=(0, -8, 0))   # 덮개
    mh.box((6, W - 10, 18), body, loc=(-D / 2 - 3, 0, z0 + 15))                  # 앞주머니
    mh.box((6.4, W - 9, 2), dark, loc=(-D / 2 - 3, 0, z0 + 22))                  # 앞주머니 지퍼 띠
    for s in (-1, 1):
        mh.box((12, 5, 14), dark, loc=(0, s * (W / 2 + 2.5), z0 + 10))           # 옆주머니
        mh.box((2, 5, H - 6), strap, loc=(D / 2 + 1, s * 8, z0 + H / 2 + 2))     # 어깨끈
        mh.box((2.4, 7, 3), col(0xC9C9C9), loc=(D / 2 + 1.2, s * 8, z0 + 14))    # 버클
    mh.box((3, 4, 6), strap, loc=(0, 0, z0 + H + 1))                             # 손잡이 고리
    return mh.save(ITEM_DIR, 'SM_SOBackpack')


BACKPACK_BP = '/Game/Inventory/Item/BP_Backpack'
SPAWN_DT = '/Game/Stick_On/Data/DT_ResourceSpawnEntries'
# 시작 옥상(P1) 의 남는 자리 하나씩: P1 판자 5/6, P1_N 못 1/2. 같은 그룹 행은 자리가 안 겹친다 (뒤 행이 남은 자리를 쓴다)
BACKPACK_ROWS = {'P1_Backpack': 'P1', 'P1_N_Backpack': 'P1_N'}


def hook_backpack():
    bp = unreal.load_asset(BACKPACK_BP)
    comp = bp_mesh_component(bp)
    comp.modify()
    comp.set_static_mesh(unreal.load_asset(ITEM_DIR + '/SM_SOBackpack'))
    comp.set_editor_property('relative_scale3d', unreal.Vector(1, 1, 1))
    eal.save_loaded_asset(bp, only_if_is_dirty=False)
    say('BP_Backpack -> SM_SOBackpack')
    dt = unreal.load_asset(SPAWN_DT)
    names = [str(n) for n in unreal.DataTableFunctionLibrary.get_data_table_row_names(dt)]
    rows = json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(dt))
    added = [r for r in BACKPACK_ROWS if r not in names]
    for row in added:
        rows.append({"Name": row, "ResourceClass": BACKPACK_BP + ".BP_Backpack_C", "Group": BACKPACK_ROWS[row], "Count": 1, "Quantity": 0})
    if added:
        dt.modify()
        unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(dt, json.dumps(rows))
        say("DT rows added %s" % added)
    eal.save_loaded_asset(dt, only_if_is_dirty=False)
    say('DT classes %s' % unreal.DataTableFunctionLibrary.get_data_table_column_as_string(dt, 'ResourceClass')[-2:])
    ch = unreal.load_asset('/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter')
    cdo = unreal.get_default_object(ch.generated_class())
    cap = cdo.get_editor_property('capsule_component')
    say('capsule r=%s hh=%s' % (cap.get_unscaled_capsule_radius(), cap.get_unscaled_capsule_half_height()))
    m = cdo.get_editor_property('mesh')
    say('mesh rel=%s %s' % (m.get_editor_property('relative_location'), m.get_editor_property('relative_rotation')))


# ------------------------------------------------------------------ BP 연결
PLANK_BP = '/Game/BuildMaterial/BP_Plank'
PICKUP_BPS = {'/Game/Inventory/Item/BP_Nail': 'SM_SONailBox', '/Game/Inventory/Item/BP_Bond': 'SM_SOBondBottle'}


def bp_mesh_component(bp):
    """BP 의 MeshComponent 템플릿 (C++ 에서 만든 루트 컴포넌트)"""
    subs = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    for h in subs.k2_gather_subobject_data_for_blueprint(bp):
        o = unreal.SubobjectDataBlueprintFunctionLibrary.get_object(unreal.SubobjectDataBlueprintFunctionLibrary.get_data(h))
        if isinstance(o, unreal.StaticMeshComponent) and o.get_name().startswith('MeshComponent'):
            return o
    return None


def hook_blueprints(planks):
    bp = unreal.load_asset(PLANK_BP)
    comp = bp_mesh_component(bp)
    comp.modify()
    comp.set_static_mesh(planks[-1])  # 에디터에 보이는 기본 모양 = 긴 판자
    comp.set_editor_property('relative_scale3d', unreal.Vector(1, 1, 1))  # 옛 Cube(2 x 0.3 x 0.05) 배율 제거
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property('mesh_variants', planks)  # 스폰될 때 서버가 하나를 고른다
    eal.save_loaded_asset(bp)
    say('BP_Plank -> variants %s' % [m.get_name() for m in planks])
    for path, mesh in PICKUP_BPS.items():
        bp = unreal.load_asset(path)
        comp = bp_mesh_component(bp)
        comp.modify()
        comp.set_static_mesh(unreal.load_asset(ITEM_DIR + '/' + mesh))
        comp.set_editor_property('relative_scale3d', unreal.Vector(1, 1, 1))
        eal.save_loaded_asset(bp, only_if_is_dirty=False)  # 템플릿만 바꾸면 패키지가 dirty 로 안 잡힌다
        say('%s -> %s' % (path, mesh))


for d in (ITEM_DIR, CINE_DIR):
    if not eal.does_directory_exist(d):
        eal.make_directory(d)
MAT = build_material()
PLANKS = [build_plank('SM_SOPlank_Short', 120, 0xD4A46A), build_plank('SM_SOPlank_Long', 240, 0x9C6B3F)]
build_nail_box()
build_bond_bottle()
build_shovel()
build_pipe()
hook_blueprints(PLANKS)
build_backpack()
hook_backpack()

out = unreal.Paths.project_saved_dir() + 'BuildProps_log.txt'
with open(out, 'w', encoding='utf-8') as fh:
    fh.write('\n'.join(log))
