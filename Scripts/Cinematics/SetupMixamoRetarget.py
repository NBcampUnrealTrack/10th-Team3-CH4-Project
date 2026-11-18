"""Mixamo FBX -> Stick On 캐릭터(Base_A_pose_GER_Skeleton) 리타겟 설정.

실행 (에디터를 닫은 상태):
  $env:MIXAMO_FBX_DIR = '<MX_*.fbx 가 있는 폴더>'
  & 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/CH4/CH4.uproject" `
    -run=pythonscript "-script=$PWD/Scripts/Cinematics/SetupMixamoRetarget.py" `
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi

- MX_Digging.fbx 하나만 With Skin 이어야 한다 (Mixamo 기준 메시/스켈레톤).
- 이미 있는 에셋은 덮어쓰지 않고 건너뛴다. 다시 만들려면 해당 에셋을 지우고 실행한다.
"""
import os
import unreal

FBX_DIR = os.environ.get('MIXAMO_FBX_DIR', '')
ROOT = '/Game/Stick_On/Cinematics'
MX_DIR = ROOT + '/Animations/Mixamo'
OUT_DIR = ROOT + '/Animations'
RIG_DIR = ROOT + '/Retarget'
TARGET_MESH = '/Game/StylizedArmyPackA/Soldiers_Animations/SK_Base_A_pose_france'
SKIN_FILE = 'MX_Digging'
ANIMS = ['MX_Digging', 'MX_StartledReaction', 'MX_PointingForward', 'MX_PanicRun',
         'MX_CatchBreath', 'MX_RaiseFlare', 'MX_HelicopterWave', 'MX_Cheering']

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
log = []


def say(msg):
    log.append(msg)
    unreal.log('[MixamoRetarget] ' + msg)


def import_anim_only(name, skeleton):
    """Without Skin FBX: Interchange 파이프라인으로 애니메이션만 기존 스켈레톤에 가져온다."""
    pipe = unreal.InterchangeGenericAssetsPipeline()
    common = pipe.get_editor_property('common_skeletal_meshes_and_animations_properties')
    common.set_editor_property('skeleton', skeleton)
    common.set_editor_property('import_only_animations', True)
    common.set_editor_property('try_auto_select_skeleton', False)
    pipe.get_editor_property('mesh_pipeline').set_editor_property('import_static_meshes', False)
    pipe.get_editor_property('animation_pipeline').set_editor_property('import_animations', True)
    pipe.get_editor_property('animation_pipeline').set_editor_property('import_bone_tracks', True)
    params = unreal.ImportAssetParameters()
    params.set_editor_property('is_automated', True)
    params.set_editor_property('replace_existing', False)
    params.set_editor_property('override_pipelines', [unreal.SoftObjectPath(pipe.get_path_name())])
    src = unreal.InterchangeManager.create_source_data(os.path.join(FBX_DIR, name + '.fbx'))
    mgr = unreal.InterchangeManager.get_interchange_manager_scripted()
    mgr.import_asset(MX_DIR + '/', src, params)
    for a in find_assets(MX_DIR, 'AnimSequence'):
        if a.get_name().startswith(name) and a.get_name() != name:
            # 'MX_Foo_Anim' 같은 이름을 'MX_Foo' 로 맞춘다
            pass
    return [a.get_name() for a in find_assets(MX_DIR, 'AnimSequence') if a.get_name().startswith(name)]


def import_fbx(name, skeleton=None):
    if skeleton:
        return import_anim_only(name, skeleton)
    ui = unreal.FbxImportUI()
    ui.set_editor_property('import_as_skeletal', True)
    ui.set_editor_property('mesh_type_to_import', unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    ui.set_editor_property('import_animations', True)
    ui.set_editor_property('import_materials', False)
    ui.set_editor_property('import_textures', False)
    if skeleton:
        ui.set_editor_property('import_mesh', False)
        ui.set_editor_property('skeleton', skeleton)
    else:
        ui.set_editor_property('import_mesh', True)
        ui.set_editor_property('create_physics_asset', False)
    ui.anim_sequence_import_data.set_editor_property('import_bone_tracks', True)
    ui.anim_sequence_import_data.set_editor_property('animation_length', unreal.FBXAnimationLengthImportType.FBXALIT_EXPORTED_TIME)
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', os.path.join(FBX_DIR, name + '.fbx'))
    task.set_editor_property('destination_path', MX_DIR)
    task.set_editor_property('destination_name', name)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    task.set_editor_property('replace_existing', False)
    task.set_editor_property('options', ui)
    tools.import_asset_tasks([task])
    return [p for p in task.get_editor_property('imported_object_paths')]


def find_assets(path, cls_name):
    out = []
    for p in eal.list_assets(path, recursive=False):
        d = eal.find_asset_data(p)
        if str(d.asset_class_path.asset_name) == cls_name:
            out.append(d.get_asset())
    return out


def bone_names(mesh):
    mod = unreal.SkeletonModifier()
    mod.set_skeletal_mesh(mesh)
    return [str(b) for b in mod.get_all_bone_names()]


def resolve(names, short):
    for n in names:
        if n == short or n.endswith(':' + short) or n.endswith('_' + short) and n.startswith('mixamorig'):
            return n
    raise RuntimeError('bone not found: ' + short)


def make_rig(asset_name, mesh, root, chains):
    path = RIG_DIR + '/' + asset_name
    if eal.does_asset_exist(path):
        say('skip existing ' + path)
        return unreal.load_asset(path)
    rig = tools.create_asset(asset_name, RIG_DIR, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    c = unreal.IKRigController.get_controller(rig)
    c.set_skeletal_mesh(mesh)
    c.set_retarget_root(root)
    for chain, start, end in chains:
        c.add_retarget_chain(chain, start, end, '')
    eal.save_loaded_asset(rig)
    say('created ' + path)
    return rig


# chain name -> (mixamo start, mixamo end, target start, target end)
CHAINS = [
    ('Spine', 'Spine', 'Spine2', 'spine_01_x', 'spine_01_x'),
    ('Neck', 'Neck', 'Neck', 'neck_x', 'neck_x'),
    ('Head', 'Head', 'Head', 'head_x', 'head_x'),
]
for side, s in (('Left', 'l'), ('Right', 'r')):
    CHAINS += [
        (side + 'Clavicle', side + 'Shoulder', side + 'Shoulder', 'shoulder_' + s, 'shoulder_' + s),
        (side + 'Arm', side + 'Arm', side + 'Hand', 'arm_stretch_' + s, 'hand_' + s),
        (side + 'Thumb', side + 'HandThumb1', side + 'HandThumb3', 'thumb1_' + s, 'thumb3_' + s),
        (side + 'Index', side + 'HandIndex1', side + 'HandIndex3', 'index1_' + s, 'index3_' + s),
        (side + 'Ring', side + 'HandRing1', side + 'HandRing3', 'ring1_' + s, 'ring3_' + s),
        (side + 'Pinky', side + 'HandPinky1', side + 'HandPinky3', 'pinky1_' + s, 'pinky3_' + s),
        (side + 'Leg', side + 'UpLeg', side + 'Foot', 'thigh_stretch_' + s, 'foot_' + s),
        (side + 'Toe', side + 'ToeBase', side + 'ToeBase', 'toes_01_' + s, 'toes_01_' + s),
    ]


def main():
    if not FBX_DIR or not os.path.isdir(FBX_DIR):
        raise RuntimeError('MIXAMO_FBX_DIR not set or missing: %r' % FBX_DIR)

    # 1) import
    meshes = find_assets(MX_DIR, 'SkeletalMesh')
    if not meshes:
        say('import %s (with skin): %s' % (SKIN_FILE, import_fbx(SKIN_FILE)))
        meshes = find_assets(MX_DIR, 'SkeletalMesh')
    if not meshes:
        raise RuntimeError('Mixamo skeletal mesh import failed')
    src_mesh = meshes[0]
    src_skel = src_mesh.get_editor_property('skeleton')
    say('source mesh %s / skeleton %s' % (src_mesh.get_path_name(), src_skel.get_path_name()))
    existing = {a.get_name() for a in find_assets(MX_DIR, 'AnimSequence')}
    for name in ANIMS:
        if any(e == name or e.startswith(name + '_') or e.startswith(name) for e in existing):
            continue
        say('import %s: %s' % (name, import_fbx(name, src_skel)))
    eal.save_directory(MX_DIR, only_if_is_dirty=False, recursive=False)
    src_anims = find_assets(MX_DIR, 'AnimSequence')
    say('source anims: ' + ', '.join(a.get_name() for a in src_anims))

    # 2) IK rigs
    tgt_mesh = unreal.load_asset(TARGET_MESH)
    sb = bone_names(src_mesh)
    src_rig = make_rig('IKR_Mixamo', src_mesh, resolve(sb, 'Hips'),
                       [(n, resolve(sb, a), resolve(sb, b)) for n, a, b, _, _ in CHAINS])
    tgt_rig = make_rig('IKR_SOPlayer', tgt_mesh, 'root_x', [(n, c, d) for n, _, _, c, d in CHAINS])

    # 3) retargeter
    rtg_path = RIG_DIR + '/RTG_Mixamo_To_SOPlayer'
    if eal.does_asset_exist(rtg_path):
        rtg = unreal.load_asset(rtg_path)
        say('skip existing ' + rtg_path)
    else:
        rtg = tools.create_asset('RTG_Mixamo_To_SOPlayer', RIG_DIR, unreal.IKRetargeter, unreal.IKRetargetFactory())
        rc = unreal.IKRetargeterController.get_controller(rtg)
        rc.set_ik_rig(unreal.RetargetSourceOrTarget.SOURCE, src_rig)
        rc.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET, tgt_rig)
        rc.set_preview_mesh(unreal.RetargetSourceOrTarget.SOURCE, src_mesh)
        rc.set_preview_mesh(unreal.RetargetSourceOrTarget.TARGET, tgt_mesh)
        rc.add_default_ops()
        rc.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.SOURCE, src_rig)
        rc.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.TARGET, tgt_rig)
        rc.auto_map_chains(unreal.AutoMapChainType.EXACT, True)
        # Mixamo T-pose 와 대상 A-pose 차이를 맞춘다
        rc.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
        eal.save_loaded_asset(rtg)
        say('created ' + rtg_path)

    # 4) batch retarget  MX_* -> A_*
    def out_name(a):
        n = a.get_name().replace('MX_', 'A_', 1)
        return n[:-5] if n.endswith('_Anim') else n

    todo = [a for a in src_anims if not eal.does_asset_exist(OUT_DIR + '/' + out_name(a))]
    if todo:
        datas = [eal.find_asset_data(a.get_path_name()) for a in todo]
        res = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
            datas, src_mesh, tgt_mesh, rtg, 'MX_', 'A_', '', '', OUT_DIR, False, False, False)
        names = []
        for d in res:
            path = str(d.package_name)
            eal.save_asset(path)
            if path.endswith('_Anim'):
                eal.rename_asset(path, path[:-5])
                path = path[:-5]
            names.append(path.rsplit('/', 1)[-1])
        say('retargeted: ' + ', '.join(names))
    else:
        say('nothing to retarget')


try:
    main()
except Exception as e:
    say('FAILED: %s' % e)
    raise
finally:
    out = os.environ.get('MIXAMO_LOG')
    if out:
        open(out, 'w', encoding='utf-8').write('\n'.join(log))
