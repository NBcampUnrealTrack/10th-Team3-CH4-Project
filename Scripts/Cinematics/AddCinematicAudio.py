"""인트로·탈출 시네마틱에 소리를 넣는다 (감탄사 + 효과음, 대사·TTS 없음).

실행 (에디터를 닫은 상태, ImportGameSounds.py 로 /Game/Stick_On/Audio/Cinematic 을 먼저 만든 뒤):
  UnrealEditor-Cmd.exe CH4.uproject -run=pythonscript -script=Scripts/Cinematics/AddCinematicAudio.py
    -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi
BuildCinematicSequences.py 가 끝날 때도 이 스크립트를 부른다 (다시 만들면 소리도 다시 들어간다).

- 시퀀스에 있던 오디오 트랙(이름이 SO_ 로 시작)은 지우고 새로 넣는다. 다른 트랙은 건드리지 않는다.
- 시각은 BuildCinematicSequences.py 의 장면 시각(초)에 맞춘다. 장면을 옮기면 여기 표도 같이 옮긴다.
"""
import unreal

CINE = '/Game/Stick_On/Audio/Cinematic/'
SEQ_DIR = '/Game/Stick_On/Cinematics/Sequences/'
log = []


def say(m):
    log.append(str(m))
    unreal.log('[CineAudio] ' + str(m))


# 트랙 이름: [(소리, 시작초, 끝초(None=소리 길이만큼), 음량, 페이드인초, 페이드아웃초)]
INTRO = {
    # 3.5~7 일하는 컷: 공사장 소리 위로 삽질
    'SO_Ambience': [('SW_SOCineSite', 3.5, 10.0, 0.7, 0.4, 1.5)],
    'SO_Dig': [('SW_SOCineDig', 4.1, None, 0.9, 0, 0), ('SW_SOCineDig', 5.3, None, 0.8, 0, 0),
               ('SW_SOCineDig', 6.5, None, 0.9, 0, 0)],
    # 7 놀람 (A 먼저, B 가 조금 뒤)
    'SO_VoiceA': [('SW_SOCineGasp', 7.15, None, 1.0, 0, 0)],  # 숨소리는 넣지 않는다 (놀라는 소리만)
    'SO_VoiceB': [('SW_SOCineGasp', 7.55, None, 0.85, 0, 0)],
    # 9 쓰나미가 보이고, 16 큰길을 덮친다. 그 뒤로 바다 소리가 계속된다
    'SO_Wave': [('SW_SOCineWaveImpact', 8.8, None, 0.9, 0.2, 1.0), ('SW_SOCineWaveImpact', 15.8, None, 1.0, 0.0, 1.5)],
    'SO_Sea': [('SW_SOCineSeaLoop', 9.0, 24.5, 0.8, 1.5, 1.0)],
    # 20.5 헬기가 위로 지나간다
    'SO_Heli': [('SW_SOCineHeli', 19.3, 24.5, 0.7, 1.5, 0.8)],
}
ESCAPE = {
    # 0 조명탄을 터뜨려 들고, 6초까지 타오른다
    'SO_Flare': [('SW_SOCineFlareLaunch', 0.0, None, 0.9, 0, 0.5), ('SW_SOCineFlareBurn', 0.2, 9.0, 0.6, 0.2, 1.5)],
    'SO_Sea': [('SW_SOCineSeaLoop', 0.0, 15.0, 0.35, 0.5, 1.0)],
    # 헬기가 바다 쪽에서 다가와 8~11 에 도착
    'SO_Heli': [('SW_SOCineHeli', 2.0, 15.0, 0.9, 4.0, 1.0)],
    # 1.2 B 가 헬기를 알아챈다. 10.4~ 둘이 환호
    'SO_VoiceA': [('SW_SOCineCheerA', 11.0, None, 1.0, 0, 0), ('SW_SOCineCheerB', 13.2, None, 0.9, 0, 0)],
    'SO_VoiceB': [('SW_SOCineGasp', 1.3, None, 0.8, 0, 0), ('SW_SOCineCheerB', 10.6, None, 1.0, 0, 0),
                  ('SW_SOCineCheerA', 12.4, None, 0.85, 0, 0)],
}


def float_channels(section):
    return section.get_channels_by_type(unreal.MovieSceneScriptingFloatChannel)


def add_audio(seq, plan):
    # 예전에 넣은 SO_ 오디오 트랙 지우기
    for track in list(seq.find_tracks_by_exact_type(unreal.MovieSceneAudioTrack)):
        if str(track.get_display_name()).startswith('SO_'):
            seq.remove_track(track)

    rate = unreal.MovieSceneSequenceExtensions.get_display_rate(seq)
    fps = rate.numerator / rate.denominator
    for track_name, items in plan.items():
        track = seq.add_track(unreal.MovieSceneAudioTrack)
        track.set_display_name(track_name)
        for row, (name, start, end, volume, fade_in, fade_out) in enumerate(items):
            sound = unreal.load_asset(CINE + name)
            if not sound:
                say('missing sound ' + name)
                continue
            if end is None:
                end = start + sound.get_editor_property('duration')
            section = track.add_section()
            section.set_sound(sound)
            section.set_row_index(row % 2)  # 겹치는 소리는 두 줄에 번갈아
            section.set_range_seconds(start, end)
            # 음량 채널(첫 번째 float 채널)에 페이드 키
            channels = float_channels(section)
            if channels:
                vol = channels[0]
                lin = unreal.MovieSceneKeyInterpolation.LINEAR
                def key(t, v):
                    vol.add_key(unreal.FrameNumber(int(round(t * fps))), v, interpolation=lin)
                if fade_in > 0:
                    key(start, 0.0)
                key(start + fade_in, volume)
                if fade_out > 0:
                    key(max(start + fade_in, end - fade_out), volume)
                    key(end, 0.0)
            say('%s %s %s %.2f~%.2f vol %.2f' % (seq.get_name(), track_name, name, start, end, volume))


def run():
    for name, plan in (('LS_Intro', INTRO), ('LS_Escape', ESCAPE)):
        seq = unreal.load_asset(SEQ_DIR + name)
        if not seq:
            say('missing sequence ' + name)
            continue
        add_audio(seq, plan)
        unreal.EditorAssetLibrary.save_loaded_asset(seq, only_if_is_dirty=False)
    with open(unreal.Paths.project_saved_dir() + 'AddCinematicAudio_log.txt', 'w', encoding='utf-8') as fh:
        fh.write('\n'.join(log))


if __name__ == '__main__':
    run()
