"""固定版MusyXの作業コピーでPCMの積・累積を広げ、出力を接続する。"""
import re


def adapt_musyx_callback(source):
    hooks = ('extern void orre_xd_audio_synth_callback(void);\n'
             'extern void orre_xd_audio_synth_blocked(unsigned);\n'
             'extern void orre_xd_audio_musyx_ring(void*);\n')
    for old, new in (
        ('  userCallback();', '  orre_xd_audio_synth_callback();\n  userCallback();'),
        ('  if (salLogicActive) {', '  if (salLogicActive) {\n    orre_xd_audio_synth_blocked(2);'),
        ('    salLogicIsWaiting = 1;', '    orre_xd_audio_synth_blocked(1);\n    salLogicIsWaiting = 1;'),
        ('    userCallback = callback;', '    orre_xd_audio_musyx_ring(salAIBufferBase);\n    userCallback = callback;'),
    ):
        if source.count(old) != 1:
            raise ValueError('固定版MusyXのDMA通知箇所が一致しません')
        source = source.replace(old, new)
    return hooks + source


def adapt_colosseum_musyx_callback(source):
    # Fixed GC6E01 uses the same ring and completion handshake with different names.
    hooks = ('extern void orre_xd_audio_synth_callback(void);\n'
             'extern void orre_xd_audio_synth_blocked(unsigned);\n'
             'extern void orre_xd_audio_musyx_ring(void*);\n')
    for old, new in (
        ('    if (lbl_8047B090) {', '    if (lbl_8047B090) {\n        orre_xd_audio_synth_blocked(2);'),
        ('    lbl_8047B0A4();', '    orre_xd_audio_synth_callback();\n    lbl_8047B0A4();'),
        ('        lbl_8047B094 = 1;', '        orre_xd_audio_synth_blocked(1);\n        lbl_8047B094 = 1;'),
        ('        lbl_8047B0A4 = callback;', '        orre_xd_audio_musyx_ring(lbl_8047B09C);\n        lbl_8047B0A4 = callback;'),
    ):
        if source.count(old) != 1:
            raise ValueError('GC6E01のMusyX DMA通知箇所が一致しません')
        source = source.replace(old, new)
    return hooks + source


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


def adapt_musyx_jump_probe(source):
    def replace(old, new):
        nonlocal source
        if source.count(old) != 1:
            raise ValueError('固定版MusyXの跳び計測箇所が一致しません: ' + old)
        source = source.replace(old, new)

    replace('static s64 mixL[FRAME], mixR[FRAME];', '''static s64 mixL[FRAME], mixR[FRAME];
extern int orre_xd_mix_probe_begin(void);
extern void orre_xd_mix_probe_voice(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, const void*);
extern void orre_xd_mix_probe_aux(const void*);
/* GX診断を有効にしたときだけ書く、ボイス1本分の作業領域。 */
static u32 orreProbeFrames[FRAME][5];''')
    signature = 'static void mix_voice(DSPvoice* v, const u8* aram, s32* auxA, s32* auxB, s32 volume)'
    replace(signature, signature[:-1] + ', int probe, int is_music)')
    replace('    int s, i;\n\n    for (s = 0;', '''    int s, i;
    if (probe)
        for (i = 0; i < FRAME; ++i)
            for (s = 0; s < 5; ++s) orreProbeFrames[i][s] = 0;

    for (s = 0;''')
    replace('            mixL[s * SUB + i] += ((s64)smp * vl) >> 15;\n'
            '            mixR[s * SUB + i] += ((s64)smp * vr) >> 15;',
            '''            const s64 dryL = ((s64)smp * vl) >> 15, dryR = ((s64)smp * vr) >> 15;
            const u32 frame = s * SUB + i;
            mixL[frame] += dryL;
            mixR[frame] += dryR;
            u32 oldLoops = 0;
            if (probe) {
                u32* row = orreProbeFrames[frame];
                row[0] = (u32)dryL;
                row[1] = (u32)dryR;
                row[2] = ((u32)pb->addr.currentAddressHi << 16) | pb->addr.currentAddressLo;
                row[3] = ratio;
                const u32 end = ((u32)pb->addr.endAddressHi << 16) | pb->addr.endAddressLo;
                row[4] = 1 | (pb->addr.loopFlag ? 32 : 0) | (row[2] > end ? 64 : 0);
                oldLoops = pb->streamLoopCnt;
            }''')
    replace('                h1 = pb->state == 1 ? next_sample(pb, aram) : 0;\n'
            '            }\n        }',
            '''                h1 = pb->state == 1 ? next_sample(pb, aram) : 0;
            }
            if (probe) orreProbeFrames[frame][4] |=
                (oldLoops != pb->streamLoopCnt ? 2 : 0) | (pb->state != 1 ? 4 : 0);
        }''')
    replace('    pb->src.last_samples[3] = (u16)h1;',
            '''    pb->src.last_samples[3] = (u16)h1;
    if (probe && dspVoice && synthVoice) {
        const u32 slot = (u32)(v - dspVoice);
        if (slot < 64) {
            const SYNTH_VOICE* owner = &synthVoice[slot];
            const VID_LIST* vid = owner->vidMasterList ? owner->vidMasterList : owner->vidList;
            const u32 end = ((u32)pb->addr.endAddressHi << 16) | pb->addr.endAddressLo;
            orre_xd_mix_probe_voice(slot, owner->id, v->smp_id, pb->addr.format,
                owner->block ? 4 : is_music ? 1 : 2, end, vid ? vid->vid : 0xFFFFFFFFu, orreProbeFrames);
        }
    }''')
    replace('    unsigned music = 0, effects = 0;', '    unsigned music = 0, effects = 0;\n    const int probe = orre_xd_mix_probe_begin();')
    for bus in ('auxA', 'auxB'):
        anchor = '            for (i = 0; i < FRAME; i++) { mixL[i] += sp->' + bus + '[r][i];'
        replace(anchor, '            if (probe) orre_xd_mix_probe_aux(sp->' + bus + '[r]);\n' + anchor)
    replace('mix_voice(v, aram, auxA, auxB, colo_volume_group(is_music));',
            'mix_voice(v, aram, auxA, auxB, colo_volume_group(is_music), probe, is_music);')
    return source


def adapt_mix_sound_cue(source):
    start = source.index('static u8 _sndPlaySE(SndData* d, u32 id, u8 vol) {')
    end = source.index('\nstatic u8 _sndPlayBGM(', start)
    function = source[start:end]
    for old, new in (
        ('    SndWork* w;', '    SndWork* w;\n    orre_xd_audio_fx_request(id, d->fxid);'),
        ('        GSsndOpen(id, 0, 0);', '        int measured = orre_xd_audio_fx_load_begin();\n'
         '        GSsndOpen(id, 0, 0);\n        orre_xd_audio_fx_load_end(measured);'),
        ('    if (!w) {', '    if (!w) {\n        orre_xd_audio_fx_fail(d->fxid, 3);\n'
         '        orre_xd_mix_probe_cue(0xFFFFFFFFu, id, d->fxid);'),
        ('    w->voice = sndFXStartEx(d->fxid, vol, w->pan, 0);',
         '    w->voice = sndFXStartEx(d->fxid, vol, w->pan, 0);\n'
         '    orre_xd_mix_probe_cue(w->voice, id, d->fxid);'),
    ):
        if function.count(old) != 1:
            raise ValueError('固定版GSsndの効果音開始箇所が一致しません')
        function = function.replace(old, new)
    hooks = ('extern "C" void orre_xd_mix_probe_cue(unsigned, unsigned, unsigned);\n'
             'extern "C" void orre_xd_audio_fx_request(unsigned, unsigned);\n'
             'extern "C" void orre_xd_audio_fx_fail(unsigned, unsigned);\n'
             'extern "C" int orre_xd_audio_fx_load_begin(void);\n'
             'extern "C" void orre_xd_audio_fx_load_end(int);\n')
    return hooks + source[:start] + function + source[end:]


def adapt_mix_fx_allocation(source):
    start = source.index('u32 synthFXStart(')
    end = source.index('\n#if MUSY_VERSION >= MUSY_VERSION_CHECK(2, 0, 1)\nint synthCheckFXRealloc', start)
    function = source[start:end]
    marker = '  return v;'
    if function.count(marker) != 1:
        raise ValueError('固定版MusyXの効果音確保箇所が一致しません')
    function = function.replace(marker, '  if (v == 0xFFFFFFFFu) orre_xd_audio_fx_fail(fid, fx == NULL ? 1 : 2);\n' + marker)
    return ('extern void orre_xd_audio_fx_fail(unsigned, unsigned);\n'
            + source[:start] + function + source[end:])


def adapt_mix_cry_cue(source):
    call = (r'^(    )return (\(u32\)\s*)?'
            r'(pokemonDB_GetVoice\(pokemon_GetPokemonDataId\(fightOutPokemonGetPokemonPtr\(fop\)\)\));$')
    source, count = re.subn(call, lambda m: f'{m[1]}u32 sound = {m[2] or ""}{m[3]};\n'
                                           f'{m[1]}orre_xd_mix_probe_cry(sound);\n'
                                           f'{m[1]}return sound;', source, flags=re.MULTILINE)
    if count != 1:
        raise ValueError('固定版の戦闘鳴き声箇所が一致しません')
    return 'extern "C" void orre_xd_mix_probe_cry(unsigned);\n' + source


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
