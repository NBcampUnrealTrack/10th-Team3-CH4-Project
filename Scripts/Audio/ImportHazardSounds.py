"""다듬은 바람·돌풍·파도 음원(PrepareHazardSounds.py 결과)을 같은 이름의 에셋으로 가져온다.

실행 (에디터를 닫고):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Audio/ImportHazardSounds.py
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi
Saved/Audio/HazardReal/SW_SO*.wav → /Game/Stick_On/Audio/Hazard (같은 이름은 덮어씀).
음원 출처와 라이선스는 SOUND_LICENSES.md 에 적는다.
"""
import os

import unreal

DEST = '/Game/Stick_On/Audio/Hazard'
SRC = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), 'Audio', 'HazardReal')
SOUNDS = [('SW_SOWindLoop', True), ('SW_SOGustRise', False), ('SW_SOGustBlow', False),
          ('SW_SOWaveApproach', False), ('SW_SOWaveCrash', False)]
log = []


def say(m):
    log.append(str(m))
    unreal.log('[HazardSounds] ' + str(m))


tasks = []
for name, _ in SOUNDS:
    path = os.path.join(SRC, name + '.wav')
    if not os.path.exists(path):
        say('missing ' + path)
        continue
    t = unreal.AssetImportTask()
    t.set_editor_property('filename', path)
    t.set_editor_property('destination_path', DEST)
    t.set_editor_property('destination_name', name)
    t.set_editor_property('replace_existing', True)
    t.set_editor_property('automated', True)
    t.set_editor_property('save', True)
    tasks.append(t)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
for name, looping in SOUNDS:
    sw = unreal.load_asset(DEST + '/' + name)
    if not sw:
        say('import failed ' + name)
        continue
    sw.set_editor_property('looping', looping)
    unreal.EditorAssetLibrary.save_loaded_asset(sw, only_if_is_dirty=False)
    say('%s duration=%.2f channels=%d looping=%s' % (name, sw.get_editor_property('duration'),
                                                     sw.get_editor_property('num_channels'), looping))

with open(unreal.Paths.project_saved_dir() + 'ImportHazardSounds_log.txt', 'w', encoding='utf-8') as fh:
    fh.write('\n'.join(log))
