"""固定版MusyXの作業コピーでPCMの積・累積を広げ、出力を接続する。"""
import re


def adapt_musyx_callback(source):
    call = '  userCallback();'
    if source.count(call) != 1:
        raise ValueError('固定版MusyXのフレームコールバックが一致しません')
    return 'extern void orre_xd_audio_synth_callback(void);\n' + source.replace(
        call, '  orre_xd_audio_synth_callback();\n' + call)


def adapt_bgm_refill_trace(source):
    start = source.index('u32 _sndStreamCallback(void* buf1')
    callback = source[start:]
    gate = ('    if (len1 + len2 < s->x18 / 2) {\n'
            '        return 0;\n'
            '    }\n'
            '    if (master->ch[0].busy[master->half] == 1 && master->ch[1].busy[other->half] == 1) {')
    if callback.count(gate) != 1:
        raise ValueError('固定版BGMの半バッファー補充条件が一致しません')
    marker = '    if (master->ch[0].busy'
    trace = '''    if (master->updated[s->right] != 1 &&
        (master->ch[0].busy[master->half] != 1 || master->ch[1].busy[other->half] != 1)) {
        orre_xd_audio_bgm_refill_wait(len1 + len2 - s->x18 / 2);
    }
'''
    position = '''    orre_xd_audio_bgm_position(len1 + len2, s->x18 / 2, s->frq > 0 ? s->frq : 0,
        master->updated[s->right] != 1 &&
        (master->ch[0].busy[master->half] != 1 || master->ch[1].busy[other->half] != 1));
'''
    return ('extern "C" void orre_xd_audio_bgm_refill_wait(unsigned);\n'
            'extern "C" void orre_xd_audio_bgm_position(unsigned, unsigned, unsigned, unsigned);\n'
            + source[:start] + callback.replace(gate, position + gate.replace(marker, trace + marker)))


def adapt_musyx_stream(source):
    sample = '      if (si->last != cpos) {'
    next_function = '\nvoid streamCorrectLoops()'
    tail = '\n    } break;'
    start = source.index('    case 2: {\n      cpos = hwGetPos(si->voice);')
    end = source.index(next_function, start)
    handler = source[start:end]
    if handler.count(sample) != 1 or handler.count(tail) != 1:
        raise ValueError('固定版MusyXのストリーム位置が一致しません')
    handler = handler.replace(sample, '      const u32 readPos = cpos, before = si->last;\n' + sample)
    handler = handler.replace(tail, '''
      if (si->state == 2 && si->size && readPos < si->size &&
          before < si->size && si->last < si->size) {
        const u32 gap = (readPos + si->size - before) % si->size;
        const u32 remaining = (readPos + si->size - si->last) % si->size;
        if (remaining <= gap) orre_xd_audio_stream_backlog(gap, remaining, si->size, si->frq);
      }''' + tail)
    return ('extern void orre_xd_audio_stream_backlog(unsigned, unsigned, unsigned, unsigned);\n'
            + source[:start] + handler + source[end:])


def adapt_musyx_pcm(source):
    def replace(old, new):
        nonlocal source
        if source.count(old) != 1:
            raise ValueError('固定版MusyXのPCM処理が一致しません: ' + old)
        source = source.replace(old, new)

    replace('static s32 mixL[FRAME], mixR[FRAME];',
            'static s64 mixL[FRAME], mixR[FRAME];\n'
            'extern void orre_xd_musyx_output(void *destination, const void *left, const void *right);\n'
            'extern void orre_xd_musyx_voices(unsigned music, unsigned effects);')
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
    replace('static s32 voice_volume(DSPvoice* v)', 'static int voice_is_music(DSPvoice* v)')
    replace('return colo_volume_group(0);', 'return 0;')
    replace('return colo_volume_group(!lbl_8047AF48[i].fxFlag || lbl_8047AF48[i].block);',
            'return !lbl_8047AF48[i].fxFlag || lbl_8047AF48[i].block;')
    replace('static void mix_voice(DSPvoice* v, const u8* aram, s32* auxA, s32* auxB)\n'
            '{\n    const s32 volume = voice_volume(v);',
            'static void mix_voice(DSPvoice* v, const u8* aram, s32* auxA, s32* auxB, s32 volume)\n{')
    replace('    DSPvoice* v;\n\n    for (i = 0; i < FRAME; i++) mixL[i] = mixR[i] = 0;',
            '    DSPvoice* v;\n    unsigned music = 0, effects = 0;\n\n'
            '    for (i = 0; i < FRAME; i++) mixL[i] = mixR[i] = 0;')
    replace('            if (v->state != 0 && v->pb != NULL) mix_voice(v, aram, auxA, auxB);',
            '            if (v->state != 0 && v->pb != NULL) {\n'
            '                const int is_music = voice_is_music(v);\n'
            '                music += is_music;\n'
            '                effects += !is_music;\n'
            '                mix_voice(v, aram, auxA, auxB, colo_volume_group(is_music));\n'
            '            }')
    replace('    orre_xd_musyx_output(dest, mixL, mixR);',
            '    orre_xd_musyx_voices(music, effects);\n    orre_xd_musyx_output(dest, mixL, mixR);')
    return source


def adapt_battle_audio_trace(source):
    signature = 'void fightSeqWazaExec(void* floor, u16 wazaId) {'
    call = '    fightSeq_CallWazaSeqCustom(floor, colo_effect_script(seq), 1);'
    if source.count(signature) != 1:
        raise ValueError('固定版の技実行入口が一致しません')
    start = source.index(signature)
    end = source.index('\nvoid fightSeqCallExec(', start)
    function = source[start:end]
    if function.count(call) != 1:
        raise ValueError('固定版の技の演出開始箇所が一致しません')
    hook = 'extern "C" void orre_xd_audio_move(unsigned move, unsigned sequence);\n'
    return source[:start] + hook + function.replace(call, '    orre_xd_audio_move(wazaId, seq);\n' + call) + source[end:]


def adapt_frame_fifo_submit(source):
    signature = 'void GSgfxGPUProcessBlock(GSgfx_GCFifoObj* old, void* buffer, void* ptr) {'
    call = 'GXEnableBreakPt(ptr); GXSetGPFifo((GXFifoObj*)f); OSRestoreInterrupts(irq);'
    if source.count(signature) != 1 or source.count(call) != 1:
        raise ValueError('固定版のフレームFIFO確定位置が一致しません')
    return source.replace(signature, 'extern "C" void orre_xd_GXSubmitFrameFifo(void*, u32);\n' + signature).replace(
        call, 'GXEnableBreakPt(ptr); orre_xd_GXSubmitFrameFifo(f, irq);')
