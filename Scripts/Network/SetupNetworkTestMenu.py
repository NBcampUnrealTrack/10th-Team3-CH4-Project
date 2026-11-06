# Run only with the editor closed, after building CH4Editor.
# Preserves the existing GameInstance Blueprint and menu level actors.
import unreal

ROOT = "/Game/Project/Tests/Network"
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
tools = unreal.AssetToolsHelpers.get_asset_tools()
parent = unreal.load_class(None, "/Script/CH4.NetworkTestMenu")
mode = unreal.load_class(None, "/Script/CH4.NetworkTestMenuGameMode")
if parent is None or mode is None:
    raise RuntimeError("Build CH4Editor first")

widget_path = ROOT + "/WBP_NetworkTestMenu"
if assets.does_asset_exist(widget_path):
    widget = unreal.load_asset(widget_path)
    if widget.get_editor_property("parent_class") != parent:
        raise RuntimeError("Refusing to replace an existing widget with another parent")
else:
    factory = unreal.WidgetBlueprintFactory()
    factory.set_editor_property("parent_class", parent)
    widget = tools.create_asset("WBP_NetworkTestMenu", ROOT, unreal.WidgetBlueprint, factory)
    if widget is None:
        raise RuntimeError("Failed to create menu widget")
unreal.BlueprintEditorLibrary.compile_blueprint(widget)
if not assets.save_loaded_asset(widget):
    raise RuntimeError("Failed to save menu widget")

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
if not levels.load_level(ROOT + "/L_NetworkMenu"):
    raise RuntimeError("Existing L_NetworkMenu is required")
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
world.get_world_settings().set_editor_property("default_game_mode", mode)
if not levels.save_current_level():
    raise RuntimeError("Failed to save menu level")
assert world.get_world_settings().get_editor_property("default_game_mode") == mode
assert assets.does_asset_exist(ROOT + "/L_NetworkTest")
assert assets.does_asset_exist(ROOT + "/BP_NetworkTestGameInstance")
unreal.log("NET_TEST_SESSION MenuAssetsConfigured PASS")
