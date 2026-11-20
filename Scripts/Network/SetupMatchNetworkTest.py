# Run after building CH4Editor, with the editor closed.
import unreal

assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
parent = unreal.load_class(None, '/Game/Stick_On/Blueprints/GameMode/BP_SOGameMode.BP_SOGameMode_C')
if not parent:
    raise RuntimeError('Missing team GameMode Blueprint')
path = '/Game/Project/Tests/Network/BP_NetworkMatchTestGameMode'
mode = unreal.load_asset(path) if assets.does_asset_exist(path) else None
if not mode:
    factory = unreal.BlueprintFactory()
    factory.set_editor_property('parent_class', parent)
    mode = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        'BP_NetworkMatchTestGameMode', '/Game/Project/Tests/Network', unreal.Blueprint, factory)
unreal.BlueprintEditorLibrary.compile_blueprint(mode)
cdo = unreal.get_default_object(mode.generated_class())
cdo.set_editor_property('require_client_readiness', True)
cdo.set_editor_property('player_controller_class', unreal.load_class(None, '/Script/CH4.NetworkTestPlayerController'))
cdo.set_editor_property('hud_class', unreal.load_class(None, '/Script/CH4.NetworkTestHUD'))
cdo.set_editor_property('default_pawn_class', unreal.load_class(None, '/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter.BP_SOPlayerCharacter_C'))
cdo.set_editor_property('player_state_class', unreal.load_class(None, '/Script/CH4.SOMatchPlayerState'))
cdo.set_editor_property('game_state_class', unreal.load_class(None, '/Script/CH4.SOGameState'))
balance = cdo.get_editor_property('balance')
if not balance.get_editor_property('data_table'):
    raise RuntimeError('Team GameMode must provide a balance row')
unreal.log('MATCH_SETUP balance=' + str(balance))
if not assets.save_loaded_asset(mode, only_if_is_dirty=False):
    raise RuntimeError('GameMode save failed')
if not levels.load_level('/Game/Stick_On/TestMaps/Player_Test/L_TestPlayer'):
    raise RuntimeError('Map load failed')
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
world.get_world_settings().set_editor_property('default_game_mode', mode.generated_class())
starts = [a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
          if isinstance(a, unreal.PlayerStart)]
if len(starts) < 2:
    raise RuntimeError('At least two PlayerStarts required')
if not levels.save_current_level():
    raise RuntimeError('Map save failed')
unreal.log('MATCH_SETUP PASS')
