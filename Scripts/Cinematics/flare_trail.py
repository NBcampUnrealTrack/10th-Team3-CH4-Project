"""조명탄 연기 궤적 공용 정의 (BuildFlareFX.py 와 BuildCinematicSequences.py 가 같이 쓴다).

연기가 손을 따라 통째로 움직이지 않도록, 연기 덩어리는 '태어난 순간의 조명탄 끝 위치'에서 올라간다.
- T_SOFlareTrail : 1px 높이 텍스처. 가로 = 시퀀스 시간(0~TRAIL_SECONDS), RGB = 그때 조명탄 끝의 월드 위치
                   (연기 액터 위치 기준 오프셋을 ±TRAIL_RANGE cm 로 0~1 에 넣음)
- MPC_SOFlareTrail.SeqTime : 시퀀스가 키로 넣는 현재 시간. 머티리얼이 이 시간으로 덩어리 나이와 태어난 시각을 계산
"""
import os
import struct
import tempfile
import zlib

import unreal

FX_DIR = '/Game/Stick_On/Cinematics/FX'
TRAIL_TEX = FX_DIR + '/T_SOFlareTrail'
TRAIL_MPC = FX_DIR + '/MPC_SOFlareTrail'
TRAIL_PARAM = 'SeqTime'
TRAIL_SECONDS = 15.0
TRAIL_RANGE = 200.0
TRAIL_SAMPLES = 256


def _write_png16(path, pixels):
    """pixels: [(r,g,b)] 0~65535, 한 줄짜리 16비트 RGB PNG"""
    raw = b'\x00' + b''.join(struct.pack('>HHH', *p) for p in pixels)

    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)

    png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', len(pixels), 1, 16, 2, 0, 0, 0))
           + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
    with open(path, 'wb') as fp:
        fp.write(png)


def import_trail(offsets):
    """offsets: TRAIL_SAMPLES 개의 (dx, dy, dz) cm. 범위를 넘으면 잘린다. 기존 에셋이 있으면 다시 가져와 덮어쓴다"""
    enc = lambda v: int(round(max(0.0, min(1.0, v / (2 * TRAIL_RANGE) + 0.5)) * 65535))
    tmp = os.path.join(tempfile.gettempdir(), 'T_SOFlareTrail.png')
    _write_png16(tmp, [tuple(enc(c) for c in o) for o in offsets])
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', tmp)
    task.set_editor_property('destination_path', FX_DIR)
    task.set_editor_property('destination_name', 'T_SOFlareTrail')
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.load_asset(TRAIL_TEX)
    tex.set_editor_property('srgb', False)
    tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_HDR)
    tex.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property('filter', unreal.TextureFilter.TF_BILINEAR)
    tex.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property('never_stream', True)
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    return tex


def ensure_mpc():
    eal = unreal.EditorAssetLibrary
    if eal.does_asset_exist(TRAIL_MPC):
        mpc = unreal.load_asset(TRAIL_MPC)
    else:
        mpc = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            'MPC_SOFlareTrail', FX_DIR, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    params = list(mpc.get_editor_property('scalar_parameters'))
    if not any(str(p.get_editor_property('parameter_name')) == TRAIL_PARAM for p in params):
        p = unreal.CollectionScalarParameter()
        p.set_editor_property('parameter_name', TRAIL_PARAM)
        p.set_editor_property('default_value', 0.0)
        params.append(p)
        mpc.set_editor_property('scalar_parameters', params)
        eal.save_loaded_asset(mpc)
    return mpc
