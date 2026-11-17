"""시네마틱용 쓰나미 파도 메시/머티리얼 생성.

게임 시네마틱에서 흔한 방식(휘어진 파도 단면 메시 + 스타일 물 셰이더 + 물보라 파티클) 중
메시와 머티리얼을 만든다. 물보라(Niagara)는 별도.

실행 (에디터를 닫은 상태):
  & 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/CH4/CH4.uproject" `
    -run=pythonscript "-script=$PWD/Scripts/Cinematics/BuildTsunamiWave.py" `
    -EnablePlugins=PythonScriptPlugin,GeometryScripting -unattended -nop4 -nosplash -nullrhi

결과: /Game/Stick_On/Cinematics/Wave/SM_SOTsunamiWave, M_SOTsunamiWave
- 파도는 +X 로 진행한다. 원점 = 파도 앞쪽 바닥 중앙. 높이 약 12m, 폭 120m.
"""
import math
import os
import unreal

DIR = '/Game/Stick_On/Cinematics/Wave'
MESH = 'SM_SOTsunamiWave'
MAT = 'M_SOTsunamiWave'
eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
MEL = unreal.MaterialEditingLibrary
log = []


def say(m):
    log.append(m)
    unreal.log('[Wave] ' + m)


# 파도 단면 (X: 진행 방향, Z: 높이), 앞쪽 바닥이 원점. 뒤로 완만히 올라가 앞으로 말리는 물마루.
PROFILE = [
    (-2600, -250), (-1800, 150), (-1100, 600), (-550, 950), (-150, 1150), (200, 1180),
    (420, 1080), (480, 930), (380, 820),          # 앞으로 말린 입술
    (220, 860), (120, 700), (60, 420), (0, 150), (0, -250),   # 입술 아래 오목한 앞면
]
HALF_WIDTH = 6000.0
BULGE = 900.0  # 가운데가 앞으로 나온 정도


def build_mesh():
    path = DIR + '/' + MESH
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    dm = unreal.DynamicMesh()
    # 스윕 프레임: X=경로 방향, Y=오른쪽(U), Z=위(V). 경로가 +Y 로 가면 오른쪽은 -X 이므로 U = -x
    poly = [unreal.Vector2D(-x, z) for x, z in PROFILE]
    path_pts = []
    n = 24
    for i in range(n + 1):
        y = -HALF_WIDTH + 2 * HALF_WIDTH * i / n
        x = -BULGE * (y / HALF_WIDTH) ** 2
        dxdy = -2 * BULGE * y / HALF_WIDTH ** 2
        yaw = math.degrees(math.atan2(1.0, dxdy))
        path_pts.append(unreal.Transform(location=unreal.Vector(x, y, 0), rotation=unreal.Rotator(0, 0, yaw)))
    opts = unreal.GeometryScriptPrimitiveOptions()
    lib = unreal.GeometryScript_Primitives
    lib.append_sweep_polygon(dm, opts, unreal.Transform(), poly, path_pts, False, True, 1.0, 1.0)
    unreal.GeometryScript_Normals.compute_split_normals(dm, unreal.GeometryScriptSplitNormalsOptions(), unreal.GeometryScriptCalculateNormalsOptions())
    box = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(dm)
    say('swept mesh bounds min=%s max=%s' % (box.min, box.max))
    copts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    copts.set_editor_property('enable_recompute_normals', False)
    copts.set_editor_property('enable_collision', False)
    sm, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, copts)
    say('mesh %s outcome=%s' % (path, outcome))
    return unreal.load_asset(path)


def build_material():
    path = DIR + '/' + MAT
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    m = tools.create_asset(MAT, DIR, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('two_sided', True)
    E = lambda cls, x, y: MEL.create_material_expression(m, cls, x, y)

    # 높이 비율 h = saturate((WorldZ - ObjectZ + 250) / 1430)
    wp = E(unreal.MaterialExpressionWorldPosition, -1400, 0)
    op = E(unreal.MaterialExpressionObjectPositionWS, -1400, 150)
    sub = E(unreal.MaterialExpressionSubtract, -1200, 50)
    MEL.connect_material_expressions(wp, '', sub, 'A')
    MEL.connect_material_expressions(op, '', sub, 'B')
    mask = E(unreal.MaterialExpressionComponentMask, -1050, 50)
    mask.set_editor_property('r', False); mask.set_editor_property('g', False); mask.set_editor_property('b', True)
    MEL.connect_material_expressions(sub, '', mask, '')
    add = E(unreal.MaterialExpressionAdd, -900, 50)
    add.set_editor_property('const_b', 250.0)
    MEL.connect_material_expressions(mask, '', add, 'A')
    div = E(unreal.MaterialExpressionDivide, -750, 50)
    div.set_editor_property('const_b', 1430.0)
    MEL.connect_material_expressions(add, '', div, 'A')
    h = E(unreal.MaterialExpressionSaturate, -600, 50)
    MEL.connect_material_expressions(div, '', h, '')

    # 아래 짙은 바다색 -> 위 밝은 청록
    deep = E(unreal.MaterialExpressionConstant3Vector, -600, -250)
    deep.set_editor_property('constant', unreal.LinearColor(0.01, 0.12, 0.28, 1))
    light = E(unreal.MaterialExpressionConstant3Vector, -600, -120)
    light.set_editor_property('constant', unreal.LinearColor(0.05, 0.55, 0.70, 1))
    water = E(unreal.MaterialExpressionLinearInterpolate, -400, -150)
    MEL.connect_material_expressions(deep, '', water, 'A')
    MEL.connect_material_expressions(light, '', water, 'B')
    MEL.connect_material_expressions(h, '', water, 'Alpha')

    # 물마루 거품: 흐르는 노이즈로 경계를 흔든 뒤 h 가 높은 곳을 흰색으로
    tc = E(unreal.MaterialExpressionWorldPosition, -1400, 350)
    tmask = E(unreal.MaterialExpressionComponentMask, -1250, 350)
    tmask.set_editor_property('r', True); tmask.set_editor_property('g', True); tmask.set_editor_property('b', False)
    MEL.connect_material_expressions(tc, '', tmask, '')
    scale = E(unreal.MaterialExpressionMultiply, -1100, 350)
    scale.set_editor_property('const_b', 0.002)
    MEL.connect_material_expressions(tmask, '', scale, 'A')
    pan = E(unreal.MaterialExpressionPanner, -950, 350)
    pan.set_editor_property('speed_x', 0.15); pan.set_editor_property('speed_y', 0.05)
    MEL.connect_material_expressions(scale, '', pan, 'Coordinate')
    noise = E(unreal.MaterialExpressionNoise, -800, 350)
    noise.set_editor_property('scale', 1.0)
    MEL.connect_material_expressions(pan, '', noise, 'Position')
    nmul = E(unreal.MaterialExpressionMultiply, -650, 350)
    nmul.set_editor_property('const_b', 0.08)
    MEL.connect_material_expressions(noise, '', nmul, 'A')
    hn = E(unreal.MaterialExpressionAdd, -500, 250)
    MEL.connect_material_expressions(h, '', hn, 'A')
    MEL.connect_material_expressions(nmul, '', hn, 'B')
    fsub = E(unreal.MaterialExpressionSubtract, -380, 250)
    fsub.set_editor_property('const_b', 0.80)
    MEL.connect_material_expressions(hn, '', fsub, 'A')
    fmul = E(unreal.MaterialExpressionMultiply, -260, 250)
    fmul.set_editor_property('const_b', 9.0)
    MEL.connect_material_expressions(fsub, '', fmul, 'A')
    foam = E(unreal.MaterialExpressionSaturate, -140, 250)
    MEL.connect_material_expressions(fmul, '', foam, '')
    white = E(unreal.MaterialExpressionConstant3Vector, -260, 100)
    white.set_editor_property('constant', unreal.LinearColor(0.9, 0.97, 1.0, 1))
    base = E(unreal.MaterialExpressionLinearInterpolate, -100, -50)
    MEL.connect_material_expressions(water, '', base, 'A')
    MEL.connect_material_expressions(white, '', base, 'B')
    MEL.connect_material_expressions(foam, '', base, 'Alpha')
    MEL.connect_material_property(base, '', unreal.MaterialProperty.MP_BASE_COLOR)

    rough = E(unreal.MaterialExpressionLinearInterpolate, -100, 450)
    rough.set_editor_property('const_a', 0.08); rough.set_editor_property('const_b', 0.7)
    MEL.connect_material_expressions(foam, '', rough, 'Alpha')
    MEL.connect_material_property(rough, '', unreal.MaterialProperty.MP_ROUGHNESS)
    spec = E(unreal.MaterialExpressionConstant, -100, 550)
    spec.set_editor_property('r', 0.7)
    MEL.connect_material_property(spec, '', unreal.MaterialProperty.MP_SPECULAR)

    MEL.recompile_material(m)
    eal.save_loaded_asset(m)
    say('material ' + path)
    return m


try:
    if not eal.does_directory_exist(DIR):
        eal.make_directory(DIR)
    mat = build_material()
    sm = build_mesh()
    sm.set_material(0, mat)
    eal.save_loaded_asset(sm)
    say('done')
except Exception as e:
    import traceback
    say('FAILED: %s\n%s' % (e, traceback.format_exc()))
    for n in ('GeometryScript_Primitives', 'GeometryScript_AssetUtils'):
        c = getattr(unreal, n, None)
        say('%s: %s' % (n, [a for a in dir(c) if not a.startswith('_')] if c else 'MISSING'))
    raise
finally:
    out = os.environ.get('CINE_LOG')
    if out:
        open(out, 'w', encoding='utf-8').write('\n'.join(log))
