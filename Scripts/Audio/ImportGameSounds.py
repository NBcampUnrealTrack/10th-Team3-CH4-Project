"""다듬은 게임·시네마틱 음원(PrepareGameSounds.py 결과 + Kenney ogg)을 같은 이름의 에셋으로 가져온다.

실행 (에디터를 닫고):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Audio/ImportGameSounds.py
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi
Saved/Audio/GameReal/Game/*      → /Game/Stick_On/Audio/Game
Saved/Audio/GameReal/Cinematic/* → /Game/Stick_On/Audio/Cinematic   (같은 이름은 덮어씀)
이름에 Loop 가 들어가거나 LOOPING 목록에 있으면 반복 재생으로 표시한다.
음원 출처와 라이선스는 SOUND_LICENSES.md 에 적는다.
"""
import glob
import os

import unreal

ROOT = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), 'Audio', 'GameReal')
FOLDERS = {'Game': '/Game/Stick_On/Audio/Game', 'Cinematic': '/Game/Stick_On/Audio/Cinematic'}
LOOPING = {'SW_SOCineFlareBurn', 'SW_SOCineSite', 'SW_SOMusicMenu', 'SW_SOMusicMatch'}
log = []


def say(m):
    log.append(str(m))
    unreal.log('[GameSounds] ' + str(m))


imported = []
tasks = []
for folder, dest in FOLDERS.items():
    files = sorted(glob.glob(os.path.join(ROOT, folder, '*.wav')) + glob.glob(os.path.join(ROOT, folder, '*.ogg')))
    for path in files:
        name = os.path.splitext(os.path.basename(path))[0]
        t = unreal.AssetImportTask()
        t.set_editor_property('filename', path)
        t.set_editor_property('destination_path', dest)
        t.set_editor_property('destination_name', name)
        t.set_editor_property('replace_existing', True)
        t.set_editor_property('automated', True)
        t.set_editor_property('save', True)
        tasks.append(t)
        imported.append((dest, name))
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

for dest, name in imported:
    sw = unreal.load_asset(dest + '/' + name)
    if not sw:
        say('import failed ' + dest + '/' + name)
        continue
    looping = 'Loop' in name or name in LOOPING
    sw.set_editor_property('looping', looping)
    unreal.EditorAssetLibrary.save_loaded_asset(sw, only_if_is_dirty=False)
    say('%s/%s duration=%.2f channels=%d looping=%s' % (dest, name, sw.get_editor_property('duration'),
                                                        sw.get_editor_property('num_channels'), looping))

with open(unreal.Paths.project_saved_dir() + 'ImportGameSounds_log.txt', 'w', encoding='utf-8') as fh:
    fh.write('\n'.join(log))
