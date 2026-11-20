import json
import os
import unreal


def path(value):
    return value.get_path_name() if value else None


def properties(obj, names):
    result = {}
    for name in names:
        try:
            value = obj.get_editor_property(name)
            result[name] = path(value) if isinstance(value, unreal.Object) else str(value)
        except Exception:
            pass
    return result


levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
levels.load_level('/Game/Stick_On/TestMaps/Player_Test/L_TestPlayer')
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
report = {'map': path(world), 'mode': properties(world.get_world_settings(), ['default_game_mode'])}
report['actors'] = []
for actor in actors.get_all_level_actors():
    report['actors'].append({'name': actor.get_actor_label(), 'class': path(actor.get_class()),
                             'location': str(actor.get_actor_location()), 'rotation': str(actor.get_actor_rotation())})

report['assets'] = {}
asset_paths = [
    '/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter',
    '/Game/Project/Tests/Network/BP_NetworkMatchTestGameMode',
    '/Game/Inventory/Item/BP_Nail', '/Game/Inventory/Item/BP_Bond',
    '/Game/Inventory/Item/BP_Backpack', '/Game/BuildMaterial/BP_Plank']
for name in ['BP_NetworkGameplayCharacter', 'BP_NetworkGameplayGameMode']:
    candidate = '/Game/Project/Tests/Network/' + name
    if unreal.get_editor_subsystem(unreal.EditorAssetSubsystem).does_asset_exist(candidate):
        asset_paths.append(candidate)
for asset_path in asset_paths:
    asset = unreal.load_asset(asset_path)
    if not asset:
        report['assets'][asset_path] = 'MISSING'
        continue
    cls = asset.generated_class()
    cdo = unreal.get_default_object(cls)
    entry = {'defaults': properties(cdo, [
        'default_pawn_class', 'player_controller_class', 'hud_class', 'player_state_class',
        'game_state_class', 'require_client_readiness', 'input_mapping_context',
        'move_action', 'look_action', 'jump_action', 'run_action', 'action_action', 'pickup_action',
        'item_id', 'quantity', 'remaining_amount'])}
    if isinstance(cdo, unreal.Actor) and not isinstance(cdo, unreal.GameModeBase):
        actor = actors.spawn_actor_from_class(cls, unreal.Vector(0, 0, 10000))
        if not actor:
            raise RuntimeError('Could not inspect actor ' + asset_path)
        entry['components'] = []
        for component in actor.get_components_by_class(unreal.ActorComponent):
            data = {'name': component.get_name(), 'class': path(component.get_class()),
                    'properties': properties(component, ['component_tags', 'replicates'])}
            if isinstance(component, unreal.SOInventoryComponent):
                data['inventory'] = properties(component, ['item_data_table', 'slot_count'])
            if isinstance(component, unreal.SceneComponent):
                data['transform'] = str(component.get_relative_transform())
                data['parent'] = path(component.get_attach_parent())
            if isinstance(component, unreal.StaticMeshComponent):
                data['mesh'] = properties(component, ['static_mesh'])
                data['mesh']['simulate_physics'] = component.is_simulating_physics()
                data['mesh']['collision_profile'] = str(component.get_collision_profile_name())
                data['sockets'] = {name: str(component.get_socket_transform(name, unreal.RelativeTransformSpace.RTS_COMPONENT))
                                   for name in ['Grip_A', 'End_0', 'End_1'] if component.does_socket_exist(name)}
            entry['components'].append(data)
        actors.destroy_actor(actor)
    try:
        context = cdo.get_editor_property('input_mapping_context')
        mappings = context.get_editor_property('default_key_mappings').get_editor_property('mappings')
        entry['mappings'] = [{'action': path(m.action), 'key': str(unreal.InputLibrary.key_get_display_name(m.key))} for m in mappings]
    except Exception:
        pass
    report['assets'][asset_path] = entry

table = unreal.load_asset('/Game/Inventory/DataTable/DT_Item')
report['items'] = json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table))
registry = unreal.AssetRegistryHelpers.get_asset_registry()
report['ui_assets'] = [str(a.package_name) for a in registry.get_all_assets() if any(
    word in str(a.asset_name).lower() for word in ['hud', 'inventory', 'slot', 'backpack'])]
export_dir = os.path.join(unreal.Paths.project_saved_dir(), 'Automation/GameplayNetwork')
os.makedirs(export_dir, exist_ok=True)
for asset_path in ['/Game/UI/WBP_SOHUD', '/Game/UI/WBP_SOItemSlot', asset_paths[0]]:
    task = unreal.AssetExportTask()
    task.object = unreal.load_asset(asset_path)
    task.filename = os.path.join(export_dir, asset_path.rsplit('/', 1)[-1] + '.t3d')
    task.automated = True
    task.prompt = False
    task.replace_identical = True
    task.exporter = unreal.ObjectExporterT3D()
    unreal.Exporter.run_asset_export_task(task)
test_map = '/Game/Project/Tests/Network/L_NetworkGameplay'
if unreal.get_editor_subsystem(unreal.EditorAssetSubsystem).does_asset_exist(test_map):
    if not levels.load_level(test_map):
        raise RuntimeError('Could not reload saved gameplay map')
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    test_actors = actors.get_all_level_actors()
    report['test_map'] = {'mode': properties(world.get_world_settings(), ['default_game_mode']), 'actors': []}
    for actor in test_actors:
        entry = {'name': actor.get_actor_label(), 'class': path(actor.get_class()), 'location': str(actor.get_actor_location())}
        if isinstance(actor, unreal.SOMaterial):
            component = actor.get_component_by_class(unreal.StaticMeshComponent)
            entry['mesh'] = path(component.static_mesh)
            entry['sockets'] = {name: component.does_socket_exist(name) for name in ['Grip_A', 'End_0', 'End_1']}
            assert all(entry['sockets'].values()), 'Missing plank sockets'
        report['test_map']['actors'].append(entry)
    assert len([a for a in test_actors if isinstance(a, unreal.PlayerStart)]) == 2
    assert len([a for a in test_actors if isinstance(a, unreal.SOMaterial)]) == 3
    test_pawn = report['assets']['/Game/Project/Tests/Network/BP_NetworkGameplayCharacter']
    components = test_pawn['components']
    assert len([c for c in components if c['class'] == '/Script/CH4.SOInventoryComponent']) == 1
    assert len([c for c in components if c['class'] == '/Script/CH4.SOMaterialInteractionComponent']) == 1
    assert any('GrabPoint' in str(c['properties']) for c in components)
output = os.path.join(unreal.Paths.project_saved_dir(), 'Automation/GameplayNetwork/asset-audit.json')
os.makedirs(os.path.dirname(output), exist_ok=True)
with open(output, 'w', encoding='utf-8') as stream:
    json.dump(report, stream, ensure_ascii=False, indent=2)
unreal.log('NET_GAMEPLAY_AUDIT PASS ' + output)
