import json
import os
import unreal


def path(value):
    return value.get_path_name() if value else None


def props(obj, names):
    values = {}
    for name in names:
        try:
            value = obj.get_editor_property(name)
            values[name] = path(value) if isinstance(value, unreal.Object) else str(value)
        except Exception:
            pass
    return values


levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
output_dir = os.path.join(unreal.Paths.project_saved_dir(), 'Automation/Showcase')
os.makedirs(output_dir, exist_ok=True)
report = {'maps': {}, 'assets': {}}
for map_path in ['/Game/Stick_On/Maps/L_ClimbGraybox',
                 '/Game/Stick_On/TestMaps/Player_Test/L_TestPlayer_TEST',
                 '/Game/UI/TEST/L_UITEST',
                 '/Game/Stick_On/TestMaps/Network/L_CoopShowcase']:
    if not assets.does_asset_exist(map_path):
        continue
    if not levels.load_level(map_path):
        raise RuntimeError('Cannot load ' + map_path)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    mode = world.get_world_settings().get_editor_property('default_game_mode')
    entry = {'mode': path(mode), 'actors': []}
    for actor in actors.get_all_level_actors():
        location = actor.get_actor_location()
        bounds, extent = actor.get_actor_bounds(False)
        data = {'name': actor.get_actor_label(), 'class': path(actor.get_class()),
                'location': [location.x, location.y, location.z],
                'rotation': str(actor.get_actor_rotation()),
                'scale': str(actor.get_actor_scale3d()),
                'bounds': str(bounds), 'extent': str(extent),
                'properties': props(actor, ['tags', 'balance', 'initial_water_z', 'water_surface'])}
        data['meshes'] = [props(c, ['static_mesh', 'mobility', 'component_tags'])
                          for c in actor.get_components_by_class(unreal.StaticMeshComponent)]
        entry['actors'].append(data)
    report['maps'][map_path] = entry

for asset_path in ['/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter',
                   '/Game/Stick_On/Blueprints/Controller/BP_SOPlayerController',
                   '/Game/Stick_On/Blueprints/GameMode/BP_SOGameMode',
                   '/Game/Stick_On/TestMaps/Player_Test/Test_BP/BP_TestGameMode',
                   '/Game/Inventory/Item/BP_PlankTest']:
    bp = unreal.load_asset(asset_path)
    cdo = unreal.get_default_object(bp.generated_class())
    report['assets'][asset_path] = props(cdo, ['default_pawn_class', 'player_controller_class',
        'player_state_class', 'game_state_class', 'balance', 'require_client_readiness',
        'hud_widget_class', 'pause_menu_class', 'input_mapping_context'])
    task = unreal.AssetExportTask()
    task.object = bp
    task.filename = os.path.join(output_dir, asset_path.rsplit('/', 1)[-1] + '.t3d')
    task.automated = True
    task.prompt = False
    task.replace_identical = True
    task.exporter = unreal.ObjectExporterT3D()
    unreal.Exporter.run_asset_export_task(task)

for asset_path in ['/Game/Stick_On/Data/DT_LevelBalance', '/Game/Stick_On/Data/DT_ResourceSpawnEntries',
                   '/Game/Inventory/DataTable/DT_Item']:
    table = unreal.load_asset(asset_path)
    report['assets'][asset_path] = json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table))

with open(os.path.join(output_dir, 'source-audit.json'), 'w', encoding='utf-8') as stream:
    json.dump(report, stream, ensure_ascii=False, indent=2)
unreal.log('SHOWCASE_SOURCE_AUDIT PASS')
