"""L_MainMenu 를 게임 맵 배경으로 바꾼다.

- 그레이박스 시절 배경(건물·잔해·물·조명·PlayerStart·조명탄·MenuOrbit)을 지운다
- L_StickOnCity 를 Always Loaded 하위 레벨로 넣는다 (팀원이 맵을 고치면 메뉴 배경도 같이 바뀐다)
- 고정 시점 카메라(태그 MenuCamera)를 둔다: 서쪽 바다 위에서 물에 잠긴 도시 전경 (맵 가장자리가 안 보이는 각도)
  SOMainMenuPlayerController 가 이 카메라를 찾아 쓴다. 에디터에서 카메라만 옮기면 시점이 바뀐다

실행 (에디터를 닫고):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Maps/SetupMainMenuMap.py
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi
"""
import unreal

MENU = '/Game/Stick_On/Maps/L_MainMenu'
CITY = '/Game/Stick_On/Maps/L_StickOnCity'
CAM_LOC = unreal.Vector(-16000, 6000, 6000)
CAM_LOOK = unreal.Vector(10000, -1500, 3000)
CAM_FOV = 55.0
KEEP = {'WorldSettings', 'Brush', 'DefaultPhysicsVolume', 'GameplayDebuggerPlayerManager', 'AbstractNavData'}
log = []

unreal.EditorLoadingAndSavingUtils.load_map(MENU)
world = unreal.EditorLevelLibrary.get_editor_world()

removed = 0
# L_MainMenu 자체의 액터만 지운다 (다시 실행할 때 이미 붙은 L_StickOnCity 액터는 건드리지 않는다)
for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor):
    if a.get_class().get_name() in KEEP or not a.get_path_name().startswith(MENU + '.'):
        continue
    log.append('remove %s (%s)' % (a.get_actor_label(), a.get_class().get_name()))
    a.destroy_actor()
    removed += 1

if any(lv.get_path_name().startswith(CITY + '.') for lv in unreal.EditorLevelUtils.get_levels(world)):
    log.append('sublevel already there: ' + CITY)
else:
    sub = unreal.EditorLevelUtils.add_level_to_world(world, CITY, unreal.LevelStreamingAlwaysLoaded)
    log.append('added sublevel %s -> %s' % (CITY, sub))

cam = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.CameraActor, CAM_LOC,
                                                         unreal.MathLibrary.find_look_at_rotation(CAM_LOC, CAM_LOOK))
cam.set_actor_label('MenuCamera')
cam.tags = [unreal.Name('MenuCamera')]
cc = cam.camera_component
cc.set_editor_property('field_of_view', CAM_FOV)
cc.set_editor_property('constrain_aspect_ratio', False)
log.append('camera %s rot %s' % (cam.get_actor_location(), cam.get_actor_rotation()))

unreal.EditorLoadingAndSavingUtils.save_map(world, MENU)
log.append('saved, removed %d actors' % removed)
open(unreal.Paths.project_saved_dir() + 'SetupMainMenuMap_log.txt', 'w', encoding='utf-8').write('\n'.join(log))
