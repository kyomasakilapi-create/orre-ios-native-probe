"""固定版MusyXの作業コピーでPCMの積・累積を広げ、出力を接続する。"""
import re


def adapt_musyx_pcm(source):
    def replace(old, new):
        nonlocal source
        if source.count(old) != 1:
            raise ValueError('固定版MusyXのPCM処理が一致しません: ' + old)
        source = source.replace(old, new)

    replace('static s32 mixL[FRAME], mixR[FRAME];',
            'static s64 mixL[FRAME], mixR[FRAME];\n'
            'extern void orre_xd_musyx_output(void *destination, const void *left, const void *right);')
    # ADPCMの予測値の飽和はデコーダーの仕様。飽和判定に至るまで符号を保つ。
    replace('s = ((nib * scale) << 11) + c1 * (s16)pb->adpcm.yn1 + c2 * (s16)pb->adpcm.yn2;',
            's64 prediction = (s64)nib * scale * 2048 + (s64)c1 * (s16)pb->adpcm.yn1'
            ' + (s64)c2 * (s16)pb->adpcm.yn2;')
    replace('s = clamp16((s + 1024) >> 11);', 's = clamp16((prediction + 1024) >> 11);')
    replace('s = (s8)aram[cur] << 8;', 's = (s8)aram[cur] * 256;')
    replace('u32 frac = pb->src.currentAddressFrac;', 'u64 frac = pb->src.currentAddressFrac;')
    replace('((s32)(h1 - h0) * (s32)frac)', '((s64)(h1 - h0) * (s64)frac)')
    # 1ブロック中の音量ランプは16ビットを超える。AUXは従来どおり符号付き32ビット。
    source, products = re.subn(r'\(smp \* (vl|vr|al|ar|as|bl|br|bs)\) >> 15',
                               r'((s64)smp * \1) >> 15', source)
    if products != 8:
        raise ValueError('固定版MusyXのチャンネルゲインが一致しません')
    replace('    for (i = 0; i < FRAME; i++) {\n'
            '        dest[i * 2] = clamp16(mixL[i]);\n'
            '        dest[i * 2 + 1] = clamp16(mixR[i]);\n'
            '    }',
            '    orre_xd_musyx_output(dest, mixL, mixR);')
    return source
