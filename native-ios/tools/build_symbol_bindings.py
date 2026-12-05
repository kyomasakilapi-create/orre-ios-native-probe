"""ゲーム由来の静的接続・登録コードをローカルbuildへ生成する。公開・実行はしない。"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess
from symbol_bindings import (CAMERA_ENTRY_POINTS, PERF_SYNC_SETTER, PERF_SYNC_SIGNATURE,
                             Scalar, Signature, parse_signature, word_signature, binding_ir,
                             bind_deck_hooks, bind_font_hooks, bind_player_hook, bind_quick_menu_tick, bind_rel_hooks,
                             isolate_camera_entries,
                             normalize_idle_registration, normalize_matrix_abi, normalize_ppc_sync,
                             restore_unload_arguments, retain_functions)
from function_providers import NAME, resolve
from xd_static_tools import compiler, compiler_include
from rewrite_ios_ir import IOS_TRIPLE
from xd_win64_ir import WIN64_TARGET
from extra_data import replace_symbols
from prepare_fifo_sdk import SIGNATURES as FIFO_SIGNATURES


INTEGER_ADAPTATIONS = {
    'Load__12WazaSequenceFPUcUlUl', 'deletePokemon__4HeroFl', 'getFollowerID__4HeroFv',
    'getLegendPokemonSize__4HeroCFv', 'isPokemonFull__5PCBOXFv',
    'isReliveReadyDarkLugiaExist__11CReliveHallFv', 'isReliveReadyPokemonExist__11CReliveHallFv',
    'itemQuantity__4HeroFUs', 'setHeroStyle__4HeroFUcb',
}
RETAIN = {
    'game_menuHologram': ['_ZN9CMetaMenu16tutorialExitKickEv', '_ZN9CMetaMenu20isAnimationStateNoneEv'],
    'game_pxdvs_GSAPI_GSScript_tiga': ['_ZN8GSscript4Tiga7mappingEv', '_ZN8GSscript4Tiga9unmappingEv',
                                       '_ZN11CChankBlockD0Ev'],
    'game_pxdvs_GSAPI_GSScript_chank': ['_ZN6CChankD0Ev'],
    'game_pxdvs_GSAPI_GSmath_GSmtx': ['_ZN5GSmtxC2Ev'],
    'game_pxdvs_app_floor_floorFieldCamera': ['_ZN16GSBinWriteStreamD2Ev'],
}
GAME_ALLOCATORS = {
    '_Znwj': 'orre_game_new', '_Znaj': 'orre_game_array_new',
    '_ZdlPv': 'orre_game_delete', '_ZdaPv': 'orre_game_array_delete',
    '_ZdlPvj': 'orre_game_sized_delete', '_ZdaPvj': 'orre_game_sized_array_delete',
}
EXPLICIT_ABI_BINDINGS = {
    '__nw__FUl': 'orre_game_new', '__nwa__FUl': 'orre_game_array_new',
    '_ZN5GSmtxC1Ev': '_ZN5GSmtxC2Ev', '_ZN16GSBinWriteStreamD1Ev': '_ZN16GSBinWriteStreamD2Ev',
    '_ZNK13tagPeopleWork10isFollowerEv': 'isFollower__13tagPeopleWorkCFv',
    '_ZNK13tagPeopleWork6isHeroEv': 'isHero__13tagPeopleWorkCFv',
    '_ZNK13tagPeopleWork11isAnimBlendEv': 'isAnimBlend__13tagPeopleWorkCFv',
}
SIZED_DELETES = {'_ZdlPvj': 'orre_game_delete', '_ZdaPvj': 'orre_game_array_delete'}
RENDERER_VERTEX_SIGNATURES = {
    'GXBegin': ('void', ('i32', 'i32', 'i16')),
    'GXClearVtxDesc': ('void', ()),
    'GXSetVtxDesc': ('void', ('i32', 'i32')),
    'GXSetVtxAttrFmt': ('void', ('i32', 'i32', 'i32', 'i32', 'i8')),
    'GXSetArray': ('void', ('i32', 'ptr', 'i8')),
    'GXCallDisplayList': ('void', ('ptr', 'i32')),
}
RENDERER_UNSIGNED_ARGUMENTS = {'GXBegin': 2, 'GXSetVtxAttrFmt': 4, 'GXSetArray': 2}
RENDERER_TEXTURE_ARGUMENTS = {
    'GXInitTexObj': ('ptr', 'ptr', 'i16', 'i16', 'i32', 'i32', 'i32', 'i8'),
    'GXInitTexObjCI': ('ptr', 'ptr', 'i16', 'i16', 'i32', 'i32', 'i32', 'i8', 'i32'),
    'GXInitTexObjLOD': ('ptr', 'i32', 'i32', 'float', 'float', 'float', 'i8', 'i8', 'i32'),
    'GXInitTexObjWrapMode': ('ptr', 'i32', 'i32'),
    'GXInitTexObjTlut': ('ptr', 'i32'),
    'GXLoadTexObj': ('ptr', 'i32'),
    'GXInitTlutObj': ('ptr', 'ptr', 'i32', 'i16'),
    'GXLoadTlut': ('ptr', 'i32'),
}
RENDERER_MATRIX_ARGUMENTS = {
    'GXLoadPosMtxImm': ('ptr', 'i32'),
    'GXLoadNrmMtxImm': ('ptr', 'i32'),
    'GXLoadTexMtxImm': ('ptr', 'i32', 'i32'),
    'GXSetProjection': ('ptr', 'i32'),
    'GXGetProjectionv': ('ptr',),
    'GXGetViewportv': ('ptr',),
    'GXProject': ('float', 'float', 'float', 'ptr', 'ptr', 'ptr', 'ptr', 'ptr', 'ptr'),
}
STARTUP_CHECKPOINTS = {
    'game_main': {'colo_game_main': {
        'pokecoloInitRomVersion': 100, 'sysvarsReadSettings': 101, 'GSmemInit': 102,
        'GSfsysCreateLocalHeap': 103, '_Z9GSgfxInitP15_GSgfxInitParms': 104,
        'ARInit': 111, 'AIInit': 112, 'GSdvdSetDVDServer': 113, 'pokecoloMain': 114,
    }},
    'game_pxdvs_GSAPI_GSgfxM_GSgfx': {'_Z9GSgfxInitP15_GSgfxInitParms': {
        'GSgfx_GCFirstInit': 105, '_Z14GSgfxVideoInitht14GSgfxVideoMode': 106, '_Z12GSgfxGPUInitv': 108,
        '_Z20GSgfxVideoSecondInitv': 109, '_Z26GSgfxRenderSetupFirstFramev': 110, '_Z13GSgfxHaltInitv': 124,
        'GSmathInit': 128, '_Z15GSgfxRenderInitv': 129, '_Z11GSgfxVFInitv': 131, '_Z14GSgfxLayerInitv': 132,
        '_Z14GSgfxTokenInitv': 133, '_Z16GSgfxPerfbarInith': 134, '_Z15GSgfxBackFBInitv': 135,
        '_Z14GSgfxResetInitv': 136, 'HSD_Init': 137,
    }},
    'game_pxdvs_GSAPI_GSgfxM_halt': {'_Z13GSgfxHaltInitv': {
        'OSDisableInterrupts': 125, 'DCFlushRange': 126, 'OSRestoreInterrupts': 127,
    }},
    'game_pxdvs_GSAPI_GSgfxM_render': {
        '_Z15GSgfxRenderInitv': {'orre_xd_GXInitFifoPtrs': 130},
        'GSgfxRender': {'_Z25GSgfxLayerBuildRenderListv': 149, '_Z20GSgfxGPUProcessBlockP15GSgfx_GCFifoObjPvS1_': 150,
                        '_Z29GSgfxRenderModuleDoPostUpdatef': 156},
        'colo.game_pxdvs_GSAPI_GSgfxM_render._ZL25_renderBreakpointCallbackv': {
            '_Z21GSgfxVideoSetXFBReadyPv': 151,
        },
    },
    'game_pxdvs_GSAPI_GSgfxM_perfbar': {'_Z16GSgfxPerfbarInith': {
        'PERFInit': 138, '_Z27GSgfxTokenSetDrawSyncCBFuncPFvPFvtEE': 139,
    }},
    'game_pxdvs_GSAPI_GSgfxM_video': {
        '_Z14GSgfxVideoInitht14GSgfxVideoMode': {'VIConfigure': 107},
        'colo.game_pxdvs_GSAPI_GSgfxM_video._ZL20_videoPreRetraceFuncm': {'VISetNextFrameBuffer': 157},
    },
    'game_pokecolo': {'pokecoloMain': {
        'GSthreadInit': 115, 'GSgfxVideoSetMode': 116, 'GSinputInit': 117, 'GSgappInit': 118,
        'GSresInit': 119, 'GSmsgInit': 120, 'GSmovieInit': 121, 'menuInit': 122, 'deckInit': 123,
        'pauseInit': 140, 'GStextureInit': 141, 'GSmodelInit': 142, 'GSpartInit': 143,
        'GSmaterialInit': 144, 'GScameraInit': 145, 'GSlightInit': 146, 'shapeInit': 147, 'GSparticleInit': 148,
    }, 'colo.game_pokecolo._ZL15_mainThreadExecmm': {'GSthreadExecuteAll': 152},
        'colo.game_pokecolo._ZL13_pokecoloInitv': {
            'menuNintendo': 153, 'floorLayerConfigLoad': 154, 'fightInit': 155,
        },
    },
    'game_menuLogoDemo': {
        'colo.game_menuLogoDemo._ZL13_NintendoInitv': {
            'colo.game_menuLogoDemo._ZL20_ProgressiveModeMainv': 158, 'fn_80087254': 158,
            'colo.game_menuLogoDemo._ZL22_ProgressiveModeChangev': 162,
            '_Z18menuGSfsysInitWaitv': 165, 'GSfsysReadWait': 166, 'menuOpen': 167, 'fadeSet': 173,
        },
        'colo.game_menuLogoDemo._ZL20_ProgressiveModeMainv': {'_ZL10_IsRestartv': 159},
        'fn_80087254': {'_ZL10_IsRestartv': 159},
        'colo.game_menuLogoDemo._ZL14_NormalModeSeqv': {'fadeCheck': 160, 'colo.game_menuLogoDemo._ZL9_menuWaitf': 161},
        'colo.game_menuLogoDemo._ZL20_NintendoWarningInitv': {'menuOpen': 163},
        'colo.game_menuLogoDemo._ZL20_NintendoWarningExitv': {'menuCloseSync': 180},
        'colo.game_menuLogoDemo._ZL21_menuGSfsysInitThreadPv': {'GSfsysInit': 164},
        'colo.game_menuLogoDemo._ZL13_NintendoMainv': {
            'GSsndInit': 168, 'soundInit': 169,
            'colo.game_menuLogoDemo._ZL18_menuSoundReadWavemmmm': 170,
            'colo.game_menuLogoDemo._ZL22_menuSoundReadWaveWaitv': (171, 172),
        },
        'colo.game_menuLogoDemo._ZL13_NintendoExitv': {
            'fadeSet': 174, 'fadeCheck': (175, 176),
        },
    },
    'game_pxdvs_GSAPI_GSsnd_GSsnd': {
        'colo.game_pxdvs_GSAPI_GSsnd_GSsnd._ZL8_sndPlaymlhm': {
            'colo.game_pxdvs_GSAPI_GSsnd_GSsnd._ZL11_sndPlayBGMP7SndDatamlhm': 177,
            'colo.game_pxdvs_GSAPI_GSsnd_GSsnd._ZL10_sndPlaySEP7SndDatamh': 178,
            'colo.game_pxdvs_GSAPI_GSsnd_GSsnd._ZL14_sndPlaySTREAMP7SndDatamlhm': 179,
        },
        'colo.game_pxdvs_GSAPI_GSsnd_GSsnd._ZL14_sndPlaySTREAMP7SndDatamlhm': {
            'colo.game_pxdvs_GSAPI_GSsnd_GSsnd._ZL18_sndStreamGetValidm': (188, 189),
            'GSfsysReadStreamingEX': (190, 191),
        },
    },
    'game_pxdvs_GSAPI_GSsnd_sndStream': {
        'colo.game_pxdvs_GSAPI_GSsnd_sndStream._ZL35_sndStreamPrepareGetData_GetNewDataP9SndStreamS0_h': {
            'GSfsysStreamGetData': (192, 193),
        },
    },
    'game_menuTitle': {
        'menuTitle': {'menuTitlePlayBGM': 194},
        'colo.game_menuTitle._ZL11_selectMenuv': {'menuTop': 195},
    },
    'game_menuTop': {
        'colo.game_menuTop._ZL15_menuTopNewGamePt': {'savedataCreate': 196},
        'colo.game_menuTop._ZL17_menuTopLoadCheckv': {'floorReturnSavePoint': 197},
    },
    'game_pxdvs_app_hero_heroMove': {
        'heroMoveMain': {'colo.game_pxdvs_app_hero_heroMove._ZL10moveLeader15HEROMOVE_MEMBER': 198},
    },
}


def add_startup_checkpoints(text, functions):
    for function, checkpoints in functions.items():
        definition = re.compile(r'^define [^\n]*@' + re.escape(function) + r'\([^\n]*\n.*?^}', re.M | re.S)
        match, = definition.finditer(text)
        body = match[0]
        for callee, steps in checkpoints.items():
            call = re.compile(r'^(  )[^\n]*\bcall\b[^\n]*@' + re.escape(callee) + r'\(', re.M)
            callsite, = call.finditer(body)
            number = steps if isinstance(steps, int) else steps[0]
            if isinstance(steps, tuple):
                end = body.index('\n', callsite.end()) + 1
                body = body[:end] + f'  call void @orre_xd_startup_checkpoint(i32 {steps[1]})\n' + body[end:]
            index = callsite.start()
            body = body[:index] + f'  call void @orre_xd_startup_checkpoint(i32 {number})\n' + body[index:]
        text = text[:match.start()] + body + text[match.end():]
    return text + '\ndeclare void @orre_xd_startup_checkpoint(i32)\n'


def bind_warning_tap(text):
    definition = re.compile(
        r'^define [^\n]*@colo\.game_menuLogoDemo\._ZL32_menuNintendoWarningButtonNormalP14tagWINDOW_WORK\([^\n]*\n.*?^}',
        re.M | re.S,
    )
    match, = definition.finditer(text)
    mask = re.compile(r'^(  %[-.\w]+ = and i32 )(%[-.\w]+)(, 4080)$', re.M)
    body, count = mask.subn(
        lambda call: f'  %orre.warning.buttons = call i32 @orre_xd_warning_buttons(i32 {call[2]})\n'
                     f'{call[1]}%orre.warning.buttons{call[3]}',
        match[0],
    )
    if count != 1:
        raise ValueError('警告画面のボタンマスクが固定版と一致しません')
    return text[:match.start()] + body + text[match.end():] + '\ndeclare i32 @orre_xd_warning_buttons(i32)\n'


def bind_pad_latch(text):
    definition = re.compile(r'^define [^\n]*@GSinputRead\(i32 noundef (%[-.\w]+)\) [^\n]*\{\n.*?^}', re.M | re.S)
    match, = definition.finditer(text)
    copy, = re.finditer(r'^  %[-.\w]+ = call ptr @memcpy\(ptr noundef %cur2, ptr noundef %raw, i32 noundef 12\)[^\n]*$',
                        match[0], re.M)
    restore, = re.finditer(r'^  %[-.\w]+ = call i32 @OSRestoreInterrupts\(', match[0], re.M)
    if copy.end() >= restore.start():
        raise ValueError('PAD入力の保存が割り込み復帰より前にありません')
    at = match.start() + restore.start()
    return text[:at] + f'  call void @orre_xd_pad_latched(i32 {match[1]})\n' + text[at:] + '\ndeclare void @orre_xd_pad_latched(i32)\n'


def bind_layer_fifo_release(text):
    destructor = re.compile(r'^define [^\n]*@_ZN10GSgfxLayerD2Ev\([^\n]*\n.*?^}', re.M | re.S)
    match, = destructor.finditer(text)
    free_call = re.compile(r'^  call void @GSmemFree\(ptr noundef (%[-.\w]+)\)[^\n]*$', re.M)
    body, count = free_call.subn(
        lambda call: f'  call void @orre_xd_before_layer_fifo_free(ptr {call[1]})\n{call[0]}',
        match[0],
    )
    if count != 2:
        raise ValueError('描画レイヤーのFIFO解放呼出しが2か所に一致しません')
    return text[:match.start()] + body + text[match.end():] + '\ndeclare void @orre_xd_before_layer_fifo_free(ptr)\n'


def rewrite_hologram_fifo(text):
    """書込ポートへのゼロの連鎖代入を、明示的な2回の書込に変える。"""
    pair = re.compile(
        r'^(  call void @colo_wgpipe_i16\(i16 0\)\n)'
        r'  (%[-.\w]+) = call i16 @colo_mmio_read16\(i32 -872382464\)\n'
        r'  (%[-.\w]+) = or i16 \2, 0\n'
        r'  call void @colo_wgpipe_i16\(i16 \3\)$', re.M)
    matches = list(pair.finditer(text))
    if len(matches) != 1:
        raise ValueError('ホログラムのFIFOゼロ書込を一意に確認できません')
    match = matches[0]
    # SSA値が他でも使われる場合は書き換えない。
    start = text.rfind('\ndefine ', 0, match.start()) + 1
    function = text[start:text.index('\n}', match.end())]
    for value in match.group(2, 3):
        if len(re.findall(r'(?<![-.\w])' + re.escape(value) + r'(?![-.\w])', function)) != 2:
            raise ValueError('ホログラムのFIFO読み戻し値に別の利用箇所があります')
    return text[:match.start()] + match[1] + match[1].rstrip('\n') + text[match.end():]


def guard_discarded_resource_flush(text):
    # The loader also drains resources with no destination. Only a real destination needs a cache flush.
    function = re.compile(
        r'^define [^\n]*@colo\.game_pxdvs_GSAPI_GSfsys_GSfsys2\.'
        r'_ZL29_fsysBackgroundTaskNormalTypeP6FsysBGh\([^\n]*\n.*?^}', re.M | re.S,
    )
    flush = re.compile(
        r'^(  call void @DCFlushRange\(ptr noundef (%[-.\w]+), i32 noundef )(%[-.\w]+)(\)[^\n]*)$', re.M,
    )
    task, = function.finditer(text)
    body, count = flush.subn(
        lambda call: f'  %orre.resource.discarded = icmp eq ptr {call[2]}, null\n'
                     f'  %orre.resource.flush_length = select i1 %orre.resource.discarded, i32 0, i32 {call[3]}\n'
                     f'{call[1]}%orre.resource.flush_length{call[4]}',
        task[0],
    )
    if count != 1:
        raise ValueError('資源の読み捨てに対応するキャッシュ更新を一意に確認できません')
    return text[:task.start()] + body + text[task.end():]


def redirect_fifo(texts, undefined, byaddr, definitions, addresses):
    sdk = {name: shape for name, shape in FIFO_SIGNATURES.items() if '_' + name in undefined}
    textures = {name: ('void', args) for name, args in RENDERER_TEXTURE_ARGUMENTS.items()}
    matrices = {name: ('void', args) for name, args in RENDERER_MATRIX_ARGUMENTS.items()}
    shapes = {**sdk, **RENDERER_VERTEX_SIGNATURES, **textures, **matrices, 'colo_mmio_read32': ('i32', ('i32',))}
    aliases = {name: 'orre_xd_' + name for name in sdk}
    aliases.update({name: 'orre_sms_' + name for name in RENDERER_VERTEX_SIGNATURES})
    aliases.update({name: 'orre_xd_' + name for name in textures.keys() | matrices.keys()})
    aliases['colo_mmio_read32'] = 'orre_xd_mmio_read32'
    for width in (8, 16, 32):
        name = f'colo_wgpipe_i{width}'
        shapes[name] = ('void', (f'i{width}',))
        aliases[name] = f'orre_xd_wgpipe_i{width}'
    symbol = re.compile(r'@(' + '|'.join(aliases) + r')(?![-\w.$])')
    seen = {}
    writes = Counter()
    for unit, text in texts.items():
        for line in text.splitlines():
            match = symbol.search(line)
            if not match:
                continue
            name = match[1]
            declaration = line.startswith('declare ')
            if not declaration and not re.search(r'\bcall\b', line[:match.start()]):
                raise ValueError(f'{unit}: 未対応のFIFO参照 {name}')
            called, signature = parse_signature(line)
            shape = (signature.result.kind, tuple(arg.kind for arg in signature.arguments))
            extension = tuple(arg.extension for arg in signature.arguments)
            expected_extension = tuple(
                'zeroext' if index == RENDERER_UNSIGNED_ARGUMENTS.get(name) or
                (name in textures and kind in ('i8', 'i16')) else ''
                for index, kind in enumerate(shapes[name][1])
            )
            if called != name or shape != shapes[name] or signature.result.extension or extension != expected_extension:
                raise ValueError(f'{unit}: FIFO参照の型が一致しません: {name}')
            if name == 'colo_mmio_read32' and not declaration and not re.search(r'\(i32 -872402924\)', line):
                raise ValueError(f'{unit}: 未対応の32ビットMMIO読出し')
            seen[name] = signature
            if not declaration and name.startswith('colo_wgpipe_'):
                writes[name.removeprefix('colo_wgpipe_')] += 1
        texts[unit] = replace_symbols(text, aliases)
        # Darwin arm64の32ビット未満の整数引数は呼出側で拡張する。
        texts[unit] = re.sub(r'(@orre_xd_wgpipe_i(8|16)\(i\2)(?=[ )])', r'\1 zeroext', texts[unit])
    if seen.keys() != aliases.keys():
        raise ValueError('未確認のFIFO接続先があります: ' + str(sorted(aliases.keys() - seen.keys())))
    for name in sdk.keys() | RENDERER_VERTEX_SIGNATURES.keys() | textures.keys() | matrices.keys():
        address = addresses.get(name, 0)
        if not 0x80003100 <= address < 0x81800000 or address & 3 or byaddr.get(address):
            raise ValueError(f'FIFO関数の原作アドレスが欠落または重複しています: {name}')
        target = aliases[name]
        byaddr[address].add(target)
        definitions[target] = seen[name]
    return aliases, dict(writes)



def bind_win64_formatting(texts, original):
    name = 'vsprintf'
    target = 'orre_xd_win64_vsprintf'
    buffers = {
        'game_pxdvs_GSAPI_GSprim_text': (256, '@_ZZ14GSprimWriteStrE3buf',
                                      r'^@_ZZ14GSprimWriteStrE3buf = internal global \[256 x i8\] '),
        'game_pxdvs_GSAPI_GSstream_GSstream': (512, '%arraydecay2',
                                            r'^  %arraydecay2 = getelementptr inbounds \[512 x i8\], ptr %buf, i32 0, i32 0$'),
    }
    imports = re.compile(r'@vsprintf(?![-\w.$])')
    declaration = re.compile(r'^(declare [^\n]*?)@vsprintf\((ptr[^,]*), ')
    call = re.compile(r'^(  %[-.\w]+ = call i32 )@vsprintf\((ptr[^,]*), ')
    expected = Signature(Scalar('i32'), (Scalar('ptr'), Scalar('ptr'), Scalar('ptr')))
    found = set()
    for unit, text in texts.items():
        references = [line for line in text.splitlines() if imports.search(line)]
        if not references:
            continue
        if (unit not in buffers or len(references) != 2 or
                any(parse_signature(line) != (name, expected) for line in references)):
            raise ValueError('固定版のWindows書式処理の呼出ABIが一致しません: ' + unit)
        size, address, allocation = buffers[unit]
        source_ir = (original / unit / 'raw.ll').read_text(encoding='utf-8')
        if (not re.search(allocation, source_ir, re.M) or
                source_ir.count('@vsprintf(ptr noundef ' + address + ',') != 1):
            raise ValueError('固定版のWindows書式処理の出力先が一致しません: ' + unit)
        updated, declarations, calls = [], 0, 0
        for line in text.split('\n'):
            if imports.search(line):
                line, declared = declaration.subn(r'\1@' + target + r'(\2, i32, ', line)
                line, called = call.subn(r'\1@' + target + rf'(\2, i32 {size}, ', line)
                declarations += declared
                calls += called
            updated.append(line)
        if (declarations, calls) != (1, 1):
            raise ValueError('固定版のWindows書式処理の呼出しが一致しません: ' + unit)
        found.add(unit)
        texts[unit] = '\n'.join(updated)
    if found != buffers.keys():
        raise ValueError('固定版のWindows書式処理の呼出しが不足しています')
    return found


def build(root, clang=None, fifo=False, matrix_abi=False, xd_rel=False, xd_menu=False, xd_player=False, xd_text=False,
          xd_deck=False, target=IOS_TRIPLE):
    root = Path(root).resolve(); original = root / 'build/native-ios-xd-audit'
    prepared = root / 'build/native-ios-xd-link-prepared'
    output = root / 'build/native-ios-xd-bindings'; output.mkdir(parents=True, exist_ok=True)
    plan = json.loads((prepared / 'manifest.json').read_text(encoding='utf-8'))
    if plan.get('ターゲット', IOS_TRIPLE) != target:
        raise ValueError('型付き接続のターゲットが一致しません')
    syms = json.loads((root / 'build/native-port-xd-pin/build/xd-game/syms_main.json').read_text(encoding='utf-8'))
    audit = json.loads((root / 'reports/native-ios-xd-static-audit.json').read_text(encoding='utf-8'))
    sources = {row['単位']: row['ソース'] for row in audit['単位別']}
    symbol_text = (root / 'build/decomp/config/GXXE01/symbols.txt').read_text(encoding='utf-8')
    local_code = {(name, int(address, 16)) for name, address in re.findall(
        r'^([^\s=]+) = \.text:0x([0-9a-fA-F]+); // (?=[^\n]*\btype:function\b)(?=[^\n]*\bscope:local\b)',
        symbol_text, re.M)}
    undefined = json.loads((root / 'reports/native-ios-xd-link-prepared.json').read_text(encoding='utf-8'))['未解決シンボル']
    raw_inputs = {}
    for row in plan['単位別']:
        path = original / row['単位'] / 'ios.ll'
        if hashlib.sha256(path.read_bytes()).hexdigest() != row['元IRのSHA256']: raise ValueError('元IRのハッシュが一致しません')
        raw_inputs[row['単位']] = path.read_text(encoding='utf-8')
    expected, _ = resolve(raw_inputs.items(), coff=target == WIN64_TARGET)
    texts = {}; byaddr = defaultdict(set); signatures = defaultdict(set); definitions = {}
    local_entries = defaultdict(set)
    replacement_units = {'game_floorRead', *RETAIN}
    for row in plan['単位別']:
        unit = row['単位']; obj = root / row['オブジェクト']
        if hashlib.sha256(obj.read_bytes()).hexdigest() != row['SHA256']: raise ValueError('オブジェクトのハッシュが一致しません: ' + unit)
        path = prepared / unit / 'ios.ll' if row['変更あり'] else original / unit / 'ios.ll'
        text = path.read_text(encoding='utf-8')
        if text != expected[unit]: raise ValueError('準備済みIRが提供元の選択規則と一致しません: ' + unit)
        if unit == 'game_floorRead': text = restore_unload_arguments(text)
        if unit in RETAIN: text = retain_functions(text, RETAIN[unit])
        if unit == 'game_pxdvs_GSAPI_GSfsys_GSfsys2':
            text = guard_discarded_resource_flush(text)
            replacement_units.add(unit)
        # Metalやlibc++からのdeleteが、原作専用のゲストヒープへ入らないようにする。
        isolated = replace_symbols(text, GAME_ALLOCATORS)
        if isolated != text:
            replacement_units.add(unit)
            text = isolated
        texts[unit] = text; local = set()
        for line in text.splitlines():
            if not line.startswith(('define ', 'declare ')): continue
            named = NAME.search(line)
            if not named: continue
            name = named[1].strip('"')
            try: _, signature = parse_signature(line); signatures[name].add(signature)
            except ValueError: signature = None
            if line.startswith('define ') and not re.search(r'\b(internal|private|available_externally)\b', line[:line.index('@')]):
                local.add(name); definitions.setdefault(name, signature)
        report = json.loads((original / unit / 'rewrite.json').read_text(encoding='utf-8'))
        addresses = {**syms['funcs'], **report['funcaddr'], **report['localfn'], **report['cxxfn']}
        addresses.update({alias: addresses[name] for name, alias in GAME_ALLOCATORS.items() if name in addresses})
        source_symbols = syms['locals'].get(sources[unit], {})
        for name in local:
            if name in addresses:
                byaddr[addresses[name]].add(name)
            elif definitions[name] and (name, source_symbols.get(name)) in local_code:
                local_entries[source_symbols[name]].add(name)
    if target == WIN64_TARGET:
        replacement_units.update(bind_win64_formatting(texts, original))
    bindings = []; declarations = {}; wrappers = []
    for symbol in undefined:
        name = symbol[1:]; address = syms['funcs'].get(name); candidates = byaddr.get(address, set())
        if name in EXPLICIT_ABI_BINDINGS or name in SIZED_DELETES:
            resolved_symbol = (EXPLICIT_ABI_BINDINGS | SIZED_DELETES)[name]
            public = GAME_ALLOCATORS.get(name, name)
            if len(signatures[public]) != 1 or definitions.get(resolved_symbol) is None:
                raise ValueError('C++の呼出型または提供元を確認できません: ' + name)
            source, destination = next(iter(signatures[public])), definitions[resolved_symbol]
            if name in SIZED_DELETES:
                pointer = Scalar('ptr')
                if (source != Signature(Scalar('void'), (pointer, Scalar('i32'))) or
                        destination != Signature(Scalar('void'), (pointer,))):
                    raise ValueError('サイズ付きdeleteのABIが一致しません: ' + name)
                wrapper = (f'define void @{public}(ptr %pointer, i32 %size) {{\nentry:\n'
                           f'  call void @{resolved_symbol}(ptr %pointer)\n  ret void\n}}\n')
            elif resolved_symbol == 'isAnimBlend__13tagPeopleWorkCFv':
                pointer = Scalar('ptr')
                if (source != Signature(Scalar('i1', 'zeroext'), (pointer,)) or
                        destination != Signature(Scalar('i8', 'zeroext'), (pointer,))):
                    raise ValueError('アニメーション合成フラグのABIが一致しません')
                wrapper = (f'define zeroext i1 @{public}(ptr %work) {{\nentry:\n'
                           f'  %mode = call zeroext i8 @{resolved_symbol}(ptr %work)\n'
                           '  %enabled = icmp ne i8 %mode, 0\n  ret i1 %enabled\n}\n')
            else:
                wrapper = binding_ir(public, source, resolved_symbol, destination)
            wrappers.append(wrapper)
            declarations[resolved_symbol] = destination.declaration(resolved_symbol)
            bindings.append({'元の名前': name, '接続先': resolved_symbol, '新しい名前': public, 'ABI照合': True})
            continue
        if not candidates: continue
        if len(candidates) != 1: raise ValueError('同じ原作アドレスの提供元を一意に決められません: ' + name)
        resolved_symbol = next(iter(candidates)); destination = definitions[resolved_symbol]
        if destination is None: raise ValueError('接続先に未対応の呼出型があります: ' + resolved_symbol)
        if len(signatures[name]) != 1: raise ValueError('呼出側の型が単位間で異なります: ' + name)
        source = next(iter(signatures[name]))
        wrappers.append(binding_ir(name, source, resolved_symbol, destination, name in INTEGER_ADAPTATIONS))
        declarations[resolved_symbol] = destination.declaration(resolved_symbol)
        bindings.append({'元の名前': name, '接続先': resolved_symbol, '原作アドレス': f'{address:08X}', '整数の型適応': name in INTEGER_ADAPTATIONS})
    aliases = {}
    fifo_writes = {}
    if fifo:
        before = texts.copy()
        texts['game_menuHologram'] = rewrite_hologram_fifo(texts['game_menuHologram'])
        aliases, fifo_writes = redirect_fifo(texts, undefined, byaddr, definitions, syms['funcs'])
        perf_sync_address = syms['funcs'].get(PERF_SYNC_SETTER)
        if perf_sync_address != 0x800D033C or byaddr.get(perf_sync_address) or PERF_SYNC_SETTER in definitions:
            raise ValueError('描画同期の原作SDKアドレスが固定版と一致しないか重複しています')
        byaddr[perf_sync_address].add(PERF_SYNC_SETTER)
        definitions[PERF_SYNC_SETTER] = PERF_SYNC_SIGNATURE
        replacement_units.update(unit for unit in texts if texts[unit] != before[unit])
        for unit, text in texts.items():
            normalized = normalize_ppc_sync(text)
            if normalized != text:
                texts[unit] = normalized
                replacement_units.add(unit)
    if matrix_abi:
        camera_entries = set()
        for unit, text in texts.items():
            normalized = normalize_matrix_abi(text)
            normalized, entries = isolate_camera_entries(normalized)
            if camera_entries.intersection(entries):
                raise ValueError('カメラの原作定義が複数の単位にあります')
            camera_entries.update(entries)
            if normalized != text:
                texts[unit] = normalized
                replacement_units.add(unit)
        if camera_entries != CAMERA_ENTRY_POINTS.keys():
            raise ValueError('カメラの原作定義が不足しています')
    if xd_rel:
        unit = 'game_pxdvs_GSAPI_GSfsys_GSfsys2'
        texts[unit] = bind_rel_hooks(texts[unit])
        replacement_units.add(unit)
    if xd_menu:
        unit = 'game_pxdvs_app_menu_menu'
        texts[unit] = bind_quick_menu_tick(texts[unit])
        replacement_units.add(unit)
    if xd_player:
        for unit, save in (('game_pxdvs_app_memcard_savedata', True), ('game_pxdvs_app_menu_menuOffScreen', False)):
            texts[unit] = bind_player_hook(texts[unit], save)
            replacement_units.add(unit)
    if xd_text:
        unit = 'game_pxdvs_GSAPI_GSmsg_GSmsg'
        texts[unit] = bind_font_hooks(texts[unit])
        replacement_units.add(unit)
    if xd_deck:
        unit = 'game_pxdvs_app_deck_deck'
        texts[unit] = bind_deck_hooks(texts[unit])
        replacement_units.add(unit)
    if fifo:
        unit = 'game_pxdvs_GSAPI_GSgapp_GSgapp'
        normalized = normalize_idle_registration(texts[unit])
        if normalized == texts[unit]:
            raise ValueError('原作GSgappのアイドル登録が見つかりません')
        texts[unit] = normalized
        replacement_units.add(unit)
        unit = 'game_pxdvs_GSAPI_GSgfxM_layer'
        texts[unit] = bind_layer_fifo_release(texts[unit])
        replacement_units.add(unit)
        unit = 'game_menuLogoDemo'
        texts[unit] = bind_warning_tap(texts[unit])
        replacement_units.add(unit)
        unit = 'game_pxdvs_GSAPI_GSinput_GSinput'
        texts[unit] = bind_pad_latch(texts[unit])
        replacement_units.add(unit)
        for unit, functions in STARTUP_CHECKPOINTS.items():
            texts[unit] = add_startup_checkpoints(texts[unit], functions)
            replacement_units.add(unit)
    clang = compiler(root, clang)
    def compile(source, obj):
        result = subprocess.run([*clang, '--no-default-config', '--target=' + target, '-O2',
                                 '-ffp-contract=off', '-fno-stack-protector', '-Wno-override-module', '-c', str(source), '-o', str(obj)], capture_output=True)
        obj.with_suffix('.log').write_bytes(result.stdout + result.stderr)
        if result.returncode: raise RuntimeError(result.stderr.decode('utf-8', errors='replace')[-2000:])
    path = output / 'bindings.ll'
    path.write_text('\n'.join(declarations.values()) + '\n\n' + '\n'.join(wrappers), encoding='utf-8', newline='\n')
    compile(path, output / 'bindings.o')
    replacements = {}; replacement_hashes = {}
    for unit in sorted(replacement_units):
        source = output / (unit + '.ll'); obj = output / (unit + '.o')
        source.write_text(texts[unit], encoding='utf-8', newline='\n'); compile(source, obj)
        replacements[unit] = obj.relative_to(root).as_posix()
        replacement_hashes[unit] = hashlib.sha256(obj.read_bytes()).hexdigest()
    # ディスク内のクラス表などが参照する、同一ソースの原作ローカル関数を追加する。
    # 変換器と明示的な接続で確定したアドレスを優先する。
    added_locals = {address: names for address, names in local_entries.items()
                    if address not in byaddr and len(names) == 1}
    byaddr.update(added_locals)
    # 一意に決まる静的関数だけを登録する。デストラクター等の曖昧な36か所を推測で選ばない。
    native = Path(__file__).resolve().parents[1]
    table = ['#include "function_dispatch.h"', '#ifdef __APPLE__', '#define ORRE_LABEL(n) "_" n',
             '#else', '#define ORRE_LABEL(n) n', '#endif']
    entries = []; ambiguous = []
    for address, names in sorted(byaddr.items()):
        if not 0x80003100 <= address < 0x81800000 or address & 3: continue
        if len(names) != 1:
            ambiguous.append({'原作アドレス': f'{address:08X}', '候補': sorted(names)}); continue
        name = next(iter(names)); identifier = 'f_' + hashlib.sha256(name.encode()).hexdigest()[:24]
        table.append('extern void ' + identifier + '(void) __asm__(ORRE_LABEL(' + json.dumps(name) + '));')
        signature = definitions[name]; floating = 'NULL'
        if signature and signature.result.kind == 'void' and not signature.arguments:
            floating = '""'
        elif signature and any(arg.kind in ('float', 'double') for arg in signature.arguments):
            floating = json.dumps(''.join({'float': 'f', 'double': 'd'}.get(arg.kind, 'i') for arg in signature.arguments))
        words = word_signature(signature)
        entries.append(f'  {{ UINT32_C({address}), {identifier}, {json.dumps(name)}, {floating}, '
                       f'{json.dumps(words) if words else "NULL"} }},')
    table += ['const OrreFunctionEntry orre_retail_functions[] = {', *entries, '};',
              'const size_t orre_retail_function_count = sizeof(orre_retail_functions) / sizeof(orre_retail_functions[0]);']
    if fifo:
        table += [
            '#include "xd_fifo_sdk.h"',
            'extern const OrreExtraImage orre_compiled_extra;',
            'int orre_retail_bind_fifo(OrreXdFifo *fifo, const OrreDiscRevision *revision, const OrreExtraState *extra) {',
            '    if (!orre_disc_revision_is_pinned_xd(revision) || !extra || extra->image != &orre_compiled_extra) return 0;',
            '    OrreGuestWindow *window = orre_xd_fifo_window(fifo);',
            '    void *object = orre_guest_pointer(window, UINT32_C(0x8043EA80), 128);',
            '    return object && orre_xd_fifo_sdk_bind_game(fifo, object, orre_retail_functions,',
            '                                               orre_retail_function_count, extra);',
            '}',
        ]
    registry = output / 'function_registry.c'
    registry.write_text('\n'.join(table) + '\n', encoding='utf-8', newline='\n')
    command = [*clang, '--no-default-config', '--target=' + target, '-ffreestanding', '-nostdinc',
               '-isystem', str(compiler_include(clang)), '-I' + str(native / 'core'),
               '-I' + str(native / 'renderer-check'), '-O2', '-c']
    for source in [registry, native / 'core/function_dispatch.c']:
        obj = output / (source.stem + '.o')
        r = subprocess.run([*command, str(source), '-o', str(obj)], capture_output=True)
        obj.with_suffix('.log').write_bytes(r.stdout + r.stderr)
        if r.returncode: raise RuntimeError(r.stderr.decode('utf-8', errors='replace')[-2000:])
    texture_aliases = {name: aliases[name] for name in RENDERER_TEXTURE_ARGUMENTS if name in aliases}
    matrix_aliases = {name: aliases[name] for name in RENDERER_MATRIX_ARGUMENTS if name in aliases}
    fifo_aliases = {name: target for name, target in aliases.items() if name not in texture_aliases and name not in matrix_aliases}
    result = {'ターゲット': target, '接続数': len(bindings), '接続': bindings, 'Unload引数修正': 2, 'FIFO接続': fifo_aliases,
              'テクスチャ接続': texture_aliases, 'GX行列接続': matrix_aliases,
              'RELフック接続': 2 if xd_rel else 0,
              'メニュー周期接続': xd_menu,
              '主人公選択フックの接続': 2 if xd_player else 0,
              'フォント帳の開閉フックの接続': 2 if xd_text else 0,
              'デッキの登録・解除フックの接続': 2 if xd_deck else 0,
              'FIFO直接書込数': fifo_writes,
              '追加オブジェクト': 'build/native-ios-xd-bindings/bindings.o',
              '追加SHA256': hashlib.sha256((output / 'bindings.o').read_bytes()).hexdigest(),
              '置換単位': replacements, '置換ハッシュ': replacement_hashes,
              'ODR保持関数': sum(len(names) for names in RETAIN.values()),
              '静的関数表': len(entries), '追加した原作ローカル関数': len(added_locals),
              '曖昧で登録しないアドレス': ambiguous,
              '関数表SHA256': hashlib.sha256((output / 'function_registry.o').read_bytes()).hexdigest(),
              'ディスパッチャSHA256': hashlib.sha256((output / 'function_dispatch.o').read_bytes()).hexdigest(),
              'ディスパッチャの全体リンク': '厳格リンクと原作の起動処理から同じ静的関数表を利用可能',
              '入力マニフェストSHA256': hashlib.sha256((prepared / 'manifest.json').read_bytes()).hexdigest(),
              'ゲーム起動': 'この生成処理では未実施'}
    (output / 'manifest.json').write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8', newline='\n')
    print(json.dumps({k: v for k, v in result.items() if k not in ('接続', '曖昧で登録しないアドレス')}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--root', required=True)
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--fifo-sdk', action='store_true', help='型を確認したFIFOとPIの参照を実装の接続先へ切り替える')
    parser.add_argument('--matrix-abi', action='store_true', help='型が異なる行列SDK呼出しを照合済みの実装へ切り替える')
    parser.add_argument('--xd-rel', action='store_true', help='XDのREL起動・終了フックを接続する')
    parser.add_argument('--xd-menu', action='store_true', help='XDのメニュー周期を接続する')
    parser.add_argument('--xd-player', action='store_true', help='XDの主人公と初期ポケモンの選択・保存を接続する')
    parser.add_argument('--xd-text', action='store_true', help='XDのフォント帳を接続する')
    parser.add_argument('--xd-deck', action='store_true', help='XDのデッキ登録を接続する')
    parser.add_argument('--target', choices=(IOS_TRIPLE, WIN64_TARGET), default=IOS_TRIPLE)
    args = parser.parse_args()
    build(args.root, args.clang, args.fifo_sdk, args.matrix_abi, args.xd_rel, args.xd_menu, args.xd_player,
          args.xd_text, args.xd_deck, args.target)
