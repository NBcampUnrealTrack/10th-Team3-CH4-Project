import json
import os
import unreal


ROOT = '/Game/Stick_On/TestMaps/Network'
MAP = ROOT + '/L_CoopShowcase'
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

# Refuse before touching either the level or its GameMode defaults on repeat runs.
if assets.does_asset_exist(MAP):
    if not levels.load_level(MAP):
        raise RuntimeError('Cannot inspect the existing showcase')
    if any(a.actor_has_tag('ShowcaseCourse') for a in actors.get_all_level_actors()):
        raise RuntimeError('Showcase placement already exists. Inspect it instead of overwriting.')


def save(asset):
    if not assets.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError('Cannot save ' + asset.get_path_name())


factory = unreal.BlueprintFactory()
factory.set_editor_property('parent_class', unreal.NetworkShowcaseGameMode)
mode_path = ROOT + '/BP_CoopShowcaseGameMode'
mode = unreal.load_asset(mode_path) if assets.does_asset_exist(mode_path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset('BP_CoopShowcaseGameMode', ROOT, unreal.Blueprint, factory)
if not mode:
    raise RuntimeError('Cannot create showcase GameMode')
unreal.BlueprintEditorLibrary.compile_blueprint(mode)
cdo = unreal.get_default_object(mode.generated_class())
source_mode = unreal.get_default_object(unreal.load_class(None, '/Game/Stick_On/Blueprints/GameMode/BP_SOGameMode.BP_SOGameMode_C'))
cdo.set_editor_property('balance', source_mode.get_editor_property('balance'))
cdo.set_editor_property('default_pawn_class', unreal.load_class(None, '/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter.BP_SOPlayerCharacter_C'))
cdo.get_editor_property('resource_spawner').set_editor_property('spawn_entries', unreal.load_asset('/Game/Stick_On/Data/DT_ResourceSpawnEntries'))
save(mode)

if not assets.does_asset_exist(MAP):
    if not levels.load_level('/Game/Stick_On/Maps/L_ClimbGraybox'):
        raise RuntimeError('Cannot load source graybox')
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, MAP):
        raise RuntimeError('Cannot save a private copy of the graybox')
# SaveMap writes a copy without switching the editor world. Explicitly load the destination.
if not levels.load_level(MAP):
    raise RuntimeError('Cannot load the private copy')
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
if any(a.actor_has_tag('ShowcaseCourse') for a in actors.get_all_level_actors()):
    raise RuntimeError('Showcase placement already exists. Inspect it instead of overwriting.')
world.get_world_settings().set_editor_property('default_game_mode', mode.generated_class())


def spawn(cls, name, location, rotation=None, fixture=False):
    actor = actors.spawn_actor_from_class(cls, unreal.Vector(*location), rotation or unreal.Rotator())
    if not actor:
        raise RuntimeError('Spawn failed: ' + name)
    actor.set_actor_label(name)
    actor.set_folder_path('Showcase/' + ('Fixtures' if fixture else 'Course'))
    actor.set_editor_property('tags', ['ShowcaseFixture'] if fixture else ['ShowcaseCourse'])
    return actor


cube_mesh = unreal.load_asset('/Engine/BasicShapes/Cube')


def cube(name, location, scale, tags=None):
    actor = spawn(unreal.StaticMeshActor, name, location)
    component = actor.static_mesh_component
    component.set_static_mesh(cube_mesh)
    component.set_collision_profile_name('BlockAll')
    component.set_mobility(unreal.ComponentMobility.STATIC)
    actor.set_actor_scale3d(unreal.Vector(*scale))
    if tags:
        actor.set_editor_property('tags', ['ShowcaseCourse'] + tags)
    return actor


def sign(name, text, location, yaw=180, color=None):
    actor = spawn(unreal.TextRenderActor, name, location, unreal.Rotator(0, yaw, 0))
    component = actor.get_component_by_class(unreal.TextRenderComponent)
    component.set_text(text)
    component.set_world_size(38)
    component.set_horizontal_alignment(unreal.HorizTextAligment.EHTA_CENTER)
    component.set_text_render_color(color or unreal.Color(80, 225, 255, 255))
    return actor


# Keep the original climb/environment actors; add a connected, repeatable demonstration route.
cube('SHOW_StartDeck', (-3650, 0, 400), (25, 28, 1))
cube('SHOW_DeckToClimb', (-2250, -700, 425), (4, 3, 0.5))
starts = [a for a in actors.get_all_level_actors() if isinstance(a, unreal.PlayerStart)]
assert len(starts) == 2
for index, actor in enumerate(starts):
    actor.set_actor_location(unreal.Vector(-4500, -600 + index * 250, 550), False, False)
    actor.set_actor_rotation(unreal.Rotator(0, 0, 0), False)

sign('SHOW_01', '01  SUPPLIES / VOICE\nF: PICK UP   V: TALK\nF1: GUIDE', (-4050, -550, 650))
bond_class = unreal.load_class(None, '/Game/Inventory/Item/BP_Bond.BP_Bond_C')
nail_class = unreal.load_class(None, '/Game/Inventory/Item/BP_Nail.BP_Nail_C')
bag_class = unreal.load_class(None, '/Game/Inventory/Item/BP_Backpack.BP_Backpack_C')
plank_class = unreal.load_class(None, '/Game/Inventory/Item/BP_PlankTest.BP_PlankTest_C')
for index, location in enumerate([(-4200, -700, 475), (-4200, -100, 475)]):
    spawn(bag_class, 'SHOW_Backpack' + str(index), location, fixture=True)
for index, y in enumerate([-950, -550, -150, 250, 650]):
    spawn(bond_class, 'SHOW_Bond' + str(index), (-3900, y, 470), fixture=True)
spawn(bond_class, 'SHOW_RaceBond', (-4500, 400, 470), fixture=True)
spawn(nail_class, 'SHOW_Nails', (-3550, -850, 470), fixture=True)

cube('SHOW_JoinWall', (-2600, 0, 650), (0.3, 18, 4))
for index, y in enumerate([-600, 0, 600]):
    plank = spawn(plank_class, 'SHOW_Plank' + str(index), (-3000, y, 530), fixture=True)
    plank.set_actor_scale3d(unreal.Vector(3, 1, 1))
sign('SHOW_02', '02  CARRY / SUPPORT / JOIN\nE: GRAB   R: SUPPORT\n1/2: BOND GUN   LMB: SPRAY', (-2650, 0, 1050))
cube('SHOW_JoinStepA', (-3150, 1030, 500), (4, 3, 1))
cube('SHOW_JoinStepB', (-2650, 1030, 500), (4, 3, 1))

cube('SHOW_Pipe', (-3400, -1100, 680), (0.25, 0.25, 4.6), ['Pipe'])
cube('SHOW_Ledge', (-3100, -1100, 530), (4, 2.5, 1.6))
sign('SHOW_03', '03  PIPE / LEDGE\nUNEQUIP GUN - LMB\nSPACE: JUMP / RELEASE', (-3300, -980, 850), yaw=90)

# Four switchback flights let players finish even when a parkour attempt fails.
# Step rise stays below the normal character step height. Original ledges remain available.
for flight in range(4):
    x = -2100 - flight * 300
    direction = 1 if flight % 2 == 0 else -1
    for step in range(20):
        y = (-700 if direction == 1 else 700) + direction * (step * 70)
        top = 450 + (flight * 20 + step + 1) * 32
        cube('SHOW_Stair_%d_%02d' % (flight, step), (x, y, top - 25), (2, 0.72, 0.5))
    y_end = 700 if direction == 1 else -700
    cube('SHOW_Landing' + str(flight), (x - 150 if flight < 3 else x, y_end, 450 + (flight + 1) * 640 - 25),
         (5 if flight < 3 else 2, 2.2, 0.5))
cube('SHOW_RoofBridge', (-2000, -700, 2985), (20, 2, 0.5))
sign('SHOW_04', '04  CLIMB / WIND / WAVES\nSTAIRS -> ROOF\nOR TRY THE ORIGINAL LEDGES', (-2100, -850, 700), yaw=-90)
sign('SHOW_05', '05  ROOFTOP FLARE\nT: ACTIVATE\nLET THE CLIENT FINISH', (0, -300, 3220))

# A marked local failure route uses the existing server-side map-boundary actor.
cube('SHOW_FailurePad', (-4400, 1100, 460), (4, 4, 0.2))
boundary = spawn(unreal.SOMapBoundary, 'SHOW_FailureBoundary', (-4400, 1100, 620))
boundary.get_component_by_class(unreal.BoxComponent).set_box_extent(unreal.Vector(180, 180, 160))
sign('SHOW_06', 'FAILURE TEST\nENTER TO DIE\nBOTH DEAD -> RETRY', (-4400, 850, 700), yaw=-90, color=unreal.Color(255, 80, 70, 255))

if not levels.save_current_level():
    raise RuntimeError('Map save failed')

# Reload saved data and check references and duplicate components, not only in-memory creation.
assert levels.load_level(MAP)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
assert world.get_world_settings().get_editor_property('default_game_mode') == mode.generated_class()
all_actors = actors.get_all_level_actors()
assert len([a for a in all_actors if isinstance(a, unreal.PlayerStart)]) == 2
assert len([a for a in all_actors if isinstance(a, unreal.SORooftopFlare)]) == 1
assert len([a for a in all_actors if isinstance(a, unreal.SOMaterial)]) == 3
pawn = actors.spawn_actor_from_class(cdo.get_editor_property('default_pawn_class'), unreal.Vector(0, 0, 10000))
assert len(pawn.get_components_by_class(unreal.SOInventoryComponent)) == 1
assert len(pawn.get_components_by_class(unreal.SOMaterialInteractionComponent)) == 1
assert len(pawn.get_components_by_class(unreal.SOBondGunComponent)) == 1
inventory = pawn.get_component_by_class(unreal.SOInventoryComponent)
assert inventory.get_editor_property('item_data_table') is not None
actors.destroy_actor(pawn)
report = {'map': MAP, 'source': '/Game/Stick_On/Maps/L_ClimbGraybox',
          'mode': mode.generated_class().get_path_name(), 'actor_count': len(all_actors),
          'fixtures': [a.get_actor_label() for a in all_actors if a.actor_has_tag('ShowcaseFixture')]}
output_dir = os.path.join(unreal.Paths.project_saved_dir(), 'Automation/Showcase')
os.makedirs(output_dir, exist_ok=True)
with open(os.path.join(output_dir, 'setup.json'), 'w', encoding='utf-8') as stream:
    json.dump(report, stream, ensure_ascii=False, indent=2)
unreal.log('SHOWCASE_SETUP PASS ' + MAP)
