import unreal


ROOT = '/Game/Project/Tests/Network'
MAP = ROOT + '/L_NetworkGameplay'
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
subobjects = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
data_library = unreal.SubobjectDataBlueprintFunctionLibrary


def blueprint(name, parent_path):
    destination = ROOT + '/' + name
    if assets.does_asset_exist(destination):
        return unreal.load_asset(destination)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property('parent_class', unreal.load_class(None, parent_path))
    result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ROOT, unreal.Blueprint, factory)
    if not result:
        raise RuntimeError('Could not create ' + destination)
    unreal.BlueprintEditorLibrary.compile_blueprint(result)
    return result


def add_component(bp, cls, name):
    handles = subobjects.k2_gather_subobject_data_for_blueprint(bp)
    for handle in handles:
        data = data_library.get_data(handle)
        if str(data_library.get_variable_name(data)) == name:
            return data_library.get_object_for_blueprint(data, bp)
    handle, reason = subobjects.add_new_subobject(unreal.AddNewSubobjectParams(
        parent_handle=handles[0], new_class=cls, blueprint_context=bp))
    if not data_library.is_handle_valid(handle):
        raise RuntimeError(str(reason))
    subobjects.rename_subobject(handle, name)
    return data_library.get_object_for_blueprint(data_library.get_data(handle), bp)


def save(asset):
    if not assets.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError('Save failed: ' + asset.get_path_name())


if assets.does_asset_exist(MAP):
    raise RuntimeError('Test map already exists. Inspect it instead of overwriting existing placement.')

pawn = blueprint('BP_NetworkGameplayCharacter',
    '/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter.BP_SOPlayerCharacter_C')
inventory = add_component(pawn, unreal.SOInventoryComponent, 'NetworkInventory')
inventory.set_editor_property('item_data_table', unreal.load_asset('/Game/Inventory/DataTable/DT_Item'))
inventory.set_editor_property('slot_count', 2)
add_component(pawn, unreal.SOMaterialInteractionComponent, 'NetworkMaterialInteraction')
grab_point = add_component(pawn, unreal.SceneComponent, 'NetworkGrabPoint')
grab_point.set_editor_property('component_tags', ['GrabPoint'])
grab_point.set_editor_property('relative_location', unreal.Vector(150, 0, 25))
unreal.BlueprintEditorLibrary.compile_blueprint(pawn)
save(pawn)

mode = blueprint('BP_NetworkGameplayGameMode', ROOT + '/BP_NetworkMatchTestGameMode.BP_NetworkMatchTestGameMode_C')
defaults = unreal.get_default_object(mode.generated_class())
defaults.set_editor_property('default_pawn_class', pawn.generated_class())
defaults.set_editor_property('player_controller_class', unreal.load_class(None, '/Script/CH4.NetworkGameplayPlayerController'))
defaults.set_editor_property('hud_class', unreal.load_class(None, '/Script/CH4.NetworkGameplayHUD'))
defaults.set_editor_property('require_client_readiness', True)
save(mode)

mesh_path = ROOT + '/SM_NetworkPlank'
mesh = unreal.load_asset(mesh_path) if assets.does_asset_exist(mesh_path) else assets.duplicate_asset('/Engine/BasicShapes/Cube', mesh_path)
if not mesh:
    raise RuntimeError('Could not create private test mesh')
for name, location in [('Grip_A', (-30, 0, 0)), ('End_0', (-50, 0, 0)), ('End_1', (50, 0, 0))]:
    previous = mesh.find_socket(name)
    if previous:
        mesh.remove_socket(previous)
    socket = unreal.StaticMeshSocket(outer=mesh)
    socket.set_editor_property('socket_name', name)
    socket.set_editor_property('relative_location', unreal.Vector(*location))
    socket.set_editor_property('relative_rotation', unreal.Rotator())
    socket.set_editor_property('relative_scale', unreal.Vector(1, 1, 1))
    mesh.add_socket(socket)
save(mesh)

if not levels.new_level(MAP):
    raise RuntimeError('Could not create test map')
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
world.get_world_settings().set_editor_property('default_game_mode', mode.generated_class())


def spawn(cls, name, location, rotation=None):
    actor = actors.spawn_actor_from_class(cls, unreal.Vector(*location), rotation or unreal.Rotator())
    if not actor:
        raise RuntimeError('Spawn failed: ' + name)
    actor.set_actor_label(name)
    actor.set_editor_property('tags', ['NetworkGameplayFixture'])
    return actor


def cube(name, location, scale):
    actor = spawn(unreal.StaticMeshActor, name, location)
    component = actor.static_mesh_component
    component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
    component.set_collision_profile_name('BlockAll')
    component.set_mobility(unreal.ComponentMobility.STATIC)
    actor.set_actor_scale3d(unreal.Vector(*scale))
    return actor


cube('NET_Floor', (0, 0, -25), (50, 50, 0.5))
cube('NET_JoinWall', (500, 0, 150), (0.2, 22, 3))
spawn(unreal.PlayerStart, 'NET_StartA', (-800, -100, 100))
spawn(unreal.PlayerStart, 'NET_StartB', (-800, 100, 100))
spawn(unreal.DirectionalLight, 'NET_Sun', (0, 0, 500), unreal.Rotator(-45, -30, 0))
spawn(unreal.SkyLight, 'NET_SkyLight', (0, 0, 500))
spawn(unreal.SkyAtmosphere, 'NET_Sky', (0, 0, 0))

bond_class = unreal.load_class(None, '/Game/Inventory/Item/BP_Bond.BP_Bond_C')
bag_class = unreal.load_class(None, '/Game/Inventory/Item/BP_Backpack.BP_Backpack_C')
plank_class = unreal.load_class(None, '/Game/BuildMaterial/BP_Plank.BP_Plank_C')
nail_class = unreal.load_class(None, '/Game/Inventory/Item/BP_Nail.BP_Nail_C')
spawn(bond_class, 'NET_RaceBond', (-680, 0, 20))
spawn(bag_class, 'NET_BackpackA', (-900, 0, 25))
spawn(bag_class, 'NET_BackpackB', (-300, 900, 25))
for index, y in enumerate([-750, -450, -150, 150, 450]):
    spawn(bond_class, 'NET_Bond' + str(index), (-300, y, 20))
spawn(nail_class, 'NET_Nails', (-300, -1050, 20))
for index, y in enumerate([-650, 0, 650]):
    plank = spawn(plank_class, 'NET_Plank' + str(index), (180, y, 10))
    component = plank.get_component_by_class(unreal.StaticMeshComponent)
    component.set_static_mesh(mesh)
    for name in ['Grip_A', 'End_0', 'End_1']:
        if not component.does_socket_exist(name):
            raise RuntimeError('Missing socket ' + name)

if not levels.save_current_level():
    raise RuntimeError('Map save failed')
unreal.log('NET_GAMEPLAY_SETUP PASS ' + MAP)
