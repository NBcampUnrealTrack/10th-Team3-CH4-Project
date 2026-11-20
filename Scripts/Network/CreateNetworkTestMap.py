# Run with UnrealEditor-Cmd -run=pythonscript -script=<this file>.
# Requires -EnablePlugins=PythonScriptPlugin. Refuses to overwrite an existing map.
# Only the generated map selects NetworkTestGameMode; production defaults stay intact.
# todo: 저장된 시험 맵의 Point Light/고정 노출을 확인하고 재생성 스크립트에 반영한다.
import unreal

MAP = "/Game/Project/Tests/Network/L_NetworkTest"
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
if assets.does_asset_exist(MAP):
    raise RuntimeError("NetworkTest map already exists; refusing to overwrite: " + MAP)

mode = unreal.load_class(None, "/Script/CH4.NetworkTestGameMode")
if mode is None:
    raise RuntimeError("Build CH4Editor before generating the network test map")

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if not levels.new_level(MAP):
    raise RuntimeError("Failed to create " + MAP)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
world.get_world_settings().set_editor_property("default_game_mode", mode)

floor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -50))
floor.set_actor_label("NetworkTestFloor")
floor.static_mesh_component.set_static_mesh(unreal.load_asset("/Engine/BasicShapes/Cube"))
floor.set_actor_scale3d(unreal.Vector(30, 30, 1))

for index, y in enumerate((-200, 200)):
    start = actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, y, 100))
    start.set_actor_label("NetworkTestStart_" + str(index + 1))

sun = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 600), unreal.Rotator(-45, 30, 0))
sun.set_actor_label("NetworkTestSun")
sun.light_component.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
sky = actors.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 400))
sky.light_component.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

if not levels.save_current_level():
    raise RuntimeError("Failed to save " + MAP)
unreal.log("NET_TEST MapCreated " + MAP)
