# Run with the editor closed after building CH4Editor.
import os
import shutil
import unreal

MAP = '/Game/Stick_On/TestMaps/Player_Test/L_TestPlayer'
MODE = '/Game/Project/Tests/Network/BP_NetworkPlayerTestGameMode'
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

parent = unreal.load_class(None, '/Script/CH4.NetworkTestGameMode')
pawn = unreal.load_class(None, '/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter.BP_SOPlayerCharacter_C')
controller = unreal.load_class(None, '/Script/CH4.NetworkTestPlayerController')
state = unreal.load_class(None, '/Script/CH4.SOPlayerState')
if not all([parent, pawn, controller, state]):
    raise RuntimeError('Missing built class or character Blueprint')

map_file = os.path.join(unreal.Paths.project_content_dir(), 'Stick_On/TestMaps/Player_Test/L_TestPlayer.umap')
backup = os.path.join(unreal.Paths.project_saved_dir(), 'CharacterIntegration/L_TestPlayer-before-network.umap')
os.makedirs(os.path.dirname(backup), exist_ok=True)
if not os.path.exists(backup):
    shutil.copy2(map_file, backup)

mode = unreal.load_asset(MODE) if assets.does_asset_exist(MODE) else None
if mode is None:
    factory = unreal.BlueprintFactory()
    factory.set_editor_property('parent_class', parent)
    mode = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        'BP_NetworkPlayerTestGameMode', '/Game/Project/Tests/Network', unreal.Blueprint, factory)
    if mode is None:
        raise RuntimeError('Could not create the network player test GameMode')
unreal.BlueprintEditorLibrary.compile_blueprint(mode)
defaults = unreal.get_default_object(mode.generated_class())
defaults.set_editor_property('default_pawn_class', pawn)
defaults.set_editor_property('player_controller_class', controller)
defaults.set_editor_property('player_state_class', state)
defaults.set_editor_property('spawn_test_targets', False)
if not assets.save_loaded_asset(mode, only_if_is_dirty=False):
    raise RuntimeError('Could not save GameMode')

if not levels.load_level(MAP):
    raise RuntimeError('Could not load player test map')
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
world.get_world_settings().set_editor_property('default_game_mode', mode.generated_class())
starts = [actor for actor in actors.get_all_level_actors() if isinstance(actor, unreal.PlayerStart)]
if not starts:
    raise RuntimeError('Player test map must contain an existing PlayerStart')
if len(starts) == 1:
    first = starts[0]
    location = first.get_actor_location() + unreal.Vector(0, 200, 0)
    second = actors.spawn_actor_from_class(unreal.PlayerStart, location, first.get_actor_rotation())
    if second is None:
        raise RuntimeError('Could not add second PlayerStart')
    second.set_actor_label('NetworkPlayerStart2')
if not levels.save_current_level():
    raise RuntimeError('Could not save player test map')
unreal.log('PLAYER_NETWORK_SETUP PASS')
