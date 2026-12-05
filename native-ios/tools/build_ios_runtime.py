"""自作SDK基盤と固定版Zstandardだけを、iPhone向け静的ライブラリーへまとめる。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
from symbol_bindings import (MATRIX_ABI_VARIANTS, PERF_SYNC_SETTER, PERF_SYNC_SIGNATURE,
                             normalize_idle_registration, normalize_matrix_abi,
                             normalize_ppc_sync, parse_signature, Scalar, Signature)
from xd_battle_rules import (GAME_CALLBACKS, GEN4_ADAPTERS, GEN4_CALLBACKS, GEN4_FUNCTIONS,
                             MECHANICS_CALLBACKS, RULE_FUNCTIONS, add_memory_reset,
                             check_selected_rules, select_rules)
from xd_online import ONLINE_CALLBACKS, ONLINE_FUNCTIONS, ONLINE_UNITS
from xd_card import CARD_EXPORTS, CARD_FUNCTIONS, CARD_IMPORTS, CARD_RENAMES
from xd_rel import interpreter_provider
from xd_resource_packs import PACK_FUNCTIONS, PACK_CALLBACKS, PACK_UNITS
from xd_player import PLAYER_CALLBACKS, PLAYER_FUNCTIONS, PLAYER_UNITS, coop_player_provider
from xd_deck import DECK_ADAPTERS, DECK_EXPORTS, DECK_FUNCTIONS, DECK_IMPORTS, deck_provider
from xd_starters import (STARTERS_ADAPTERS, STARTERS_CALLBACKS, STARTERS_EXPORTS,
                         STARTERS_FUNCTIONS, STARTERS_IMPORTS, starters_provider)
from xd_text import FONT_EXPORTS, FONT_IMPORTS, GLYPH_EXPORTS, GLYPH_IMPORTS, TEXT_FUNCTIONS, font_provider
from xd_game_features import (EXP_PANEL_RENAMES, FEATURE_CALLBACKS, FEATURE_FUNCTIONS, FEATURE_UNITS,
                              QUICK_MENU_FUNCTIONS, SAVE_STAMP_FUNCTIONS, SHADOW_FUNCTIONS, TM_FUNCTIONS,
                              exp_panel_provider, inter_font_provider, quick_menu_provider)


BATTLE_GAMEPLAY = frozenset(('colo_infinite_tms', 'colo_exp_all_passes', 'colo_exp_all_begin',
                             'colo_exp_all_gain', 'colo_exp_all_note', 'colo_exp_all_says',
                             'colo_exp_all_bars', 'colo_exp_all_levelup_skip'))
MATRIX_FUNCTIONS = frozenset('''
    C_MTXFrustum C_MTXLightFrustum C_MTXLightOrtho C_MTXLightPerspective C_MTXLookAt C_MTXOrtho C_MTXPerspective
    C_QUATRotAxisRad C_QUATSlerp C_VECDistance
    PSMTXConcat PSMTXCopy PSMTXIdentity PSMTXMultVec PSMTXMultVecSR PSMTXQuat PSMTXRotAxisRad
    PSMTXScale PSMTXScaleApply PSMTXTrans PSMTXTransApply PSMTXTranspose PSQUATMultiply
    PSVECAdd PSVECCrossProduct PSVECDistance PSVECDotProduct PSVECMag PSVECNormalize PSVECScale
    PSVECSquareDistance PSVECSquareMag PSVECSubtract
    C_QUATLerp C_QUATMtx PSQUATInverse
'''.split()) | MATRIX_ABI_VARIANTS
FIFO_FUNCTIONS = frozenset(('colo_xd_layer_fifo_size', 'colo_xd_frame_wait_abort'))
LOCKED_CACHE_FUNCTIONS = frozenset('LCEnable LCStoreData LCQueueLength LCQueueWait'.split())
GS_THREAD_FUNCTIONS = frozenset('PortGSthread_' + name for name in ('Create', 'SetArg', 'Run', 'SwitchToScheduler', 'Destroy'))
PAD_FUNCTIONS = frozenset('''
    PADInit PADRead PADReset PADRecalibrate PADSetAnalogMode PADSetSamplingCallback PADControlAllMotors
    SIProbe SIGetTypeAsync SITransfer SISetSamplingRate
'''.split())
DSP_FUNCTIONS = frozenset('DSPInit DSPAddTask DSPCancelTask DSPCheckMailToDSP DSPSendMailToDSP'.split())
DSP_CALLBACKS = frozenset(('salAiGetDest', 'colo_musyx_mix'))
AI_FUNCTIONS = frozenset('AIInit AIInitDMA AIRegisterDMACallback AIStartDMA AIStopDMA'.split())
HSD_FUNCTIONS = frozenset(('hsdForgetClassLibrary', 'hsdObjIsDescendantOf'))
BATTLE_CLOCK_FUNCTIONS = frozenset('colo_battle_anim colo_battle_sound_ok colo_battle_wait_stepf colo_xd_clock_scale'.split())
BATTLE_CLOCK_CALLBACKS = frozenset(('wazaSequenceSysGetActiveWazaNum', 'windowGetActiveID'))
CONSOLE_CONTROL_FUNCTIONS = frozenset('''
    DBIsDebuggerPresent OSGetResetCode OSGetResetButtonState OSRegisterResetFunction OSSetErrorHandler OSSetIdleFunction OSResetSystem
'''.split())
REL_FUNCTIONS = frozenset(('OSLinkFixed', 'OSUnlink'))
THP_FUNCTIONS = frozenset(('THPInit', 'THPVideoDecode', 'THPAudioDecode'))
FRAME_FUNCTIONS = frozenset(('colo_xd_frame_start', 'colo_xd_console_frames', 'colo_xd_frame_part',
                            'colo_console_frame', 'colo_xd_frame_time', 'colo_fps', 'colo_vi_is_half_tick',
                            'colo_vi_whole_frame', 'colo_xd_frame_whole', 'colo_xd_lock_hold',
                            'colo_xd_unlocked_time', 'colo_xd_whole_frame_time'))
ARAM_FUNCTIONS = frozenset(('ARInit', 'ARGetSize', 'ARGetBaseAddress', 'ARGetDMAStatus',
                           'ARQInit', 'ARQGetChunkSize', 'ARQSetChunkSize', 'ARQPostRequest', 'colo_aram_base'))
PERF_FUNCTIONS = frozenset(('PERFInit', 'PERFStartFrame', 'PERFEndFrame', 'PERFPreDraw', 'PERFPostDraw',
                           'PERFDumpScreen', 'PERFStartAutoSampling', 'PERFStopAutoSampling', 'PERFSetDrawBWBarKey',
                           PERF_SYNC_SETTER))
HOST_COMPAT_FUNCTIONS = frozenset(('DCFlushRangeNoSync', 'DCInvalidateRange', 'DCStoreRange',
                                   'DCStoreRangeNoSync', 'OSTicksToCalendarTime', 'PPCSync', '__OSReschedule',
                                   'colo_xd_alloc_failed', 'stricmp'))


def windows_scalar_abi(signature):
    # Win64 right-justifies narrow integer values. The receiver reads the declared low bits.
    # Legacy annotations in the translated IR do not widen or change those values.
    def narrow(scalar):
        if scalar.kind in ('i8', 'i16'):
            return Scalar(scalar.kind)
        return scalar
    return Signature(narrow(signature.result), tuple(narrow(arg) for arg in signature.arguments))


def check_abi(inputs, implementations, names, imports=(), indirect=None, *, windows=False):
    def parse(line):
        name, signature = parse_signature(line)
        return name, windows_scalar_abi(signature) if windows else signature

    indirect = indirect or {}
    signatures = {}
    prefix = re.compile(r'@(' + '|'.join(sorted(names)) + r')\(')
    callbacks = {}
    for text in implementations:
        for line in text.splitlines():
            if line.startswith('define ') and prefix.search(line):
                name, signature = parse(line)
                if name in signatures:
                    raise ValueError(f'実装が重複しています: {name}')
                signatures[name] = signature
            elif line.startswith('declare ') and imports:
                name = re.search(r'@([\w.]+)\(', line)
                if name and name[1] in imports:
                    callbacks[name[1]] = parse(line)[1]
    if signatures.keys() != names:
        raise ValueError(f'提供元が不足しています: {sorted(names - signatures.keys())}')
    for name, signature in indirect.items():
        if signatures.get(name) != signature:
            raise ValueError(f'原作アドレスで呼ぶ関数のABIが一致しません: {name}')
    seen = set()
    if len(inputs) != 552:
        raise ValueError('ABI照合には原作552単位が必要です')
    if callbacks.keys() != set(imports):
        raise ValueError('原作側のコールバック宣言が不足しています')
    callback_definitions = set()
    for path in inputs:
        text = path.read_text(encoding='utf-8')
        if 'PPCSync' in names:
            text = normalize_ppc_sync(text)
        if 'OSSetIdleFunction' in names:
            text = normalize_idle_registration(text)
        if MATRIX_ABI_VARIANTS <= names:
            text = normalize_matrix_abi(text)
        for line in text.splitlines():
            if prefix.search(line):
                name, signature = parse(line)
                if line.startswith('define ') or name not in signatures or signature != signatures[name]:
                    raise ValueError(f'{path.parent.name}: ABIと提供元が一致しません: {name}')
                seen.add(name)
            elif callbacks and line.startswith('define '):
                name = re.search(r'@([\w.]+)\(', line)
                if name and name[1] in callbacks:
                    if name[1] in callback_definitions or parse(line)[1] != callbacks[name[1]]:
                        raise ValueError(f'{path.parent.name}: 原作コールバックのABIが一致しません: {name[1]}')
                    callback_definitions.add(name[1])
    if seen | indirect.keys() != names:
        raise ValueError(f'呼出元が不足しています: {sorted(names - seen - indirect.keys())}')
    if callback_definitions != callbacks.keys():
        raise ValueError(f'原作コールバックが不足しています: {sorted(callbacks.keys() - callback_definitions)}')


def check_report_abi(inputs, implementations):
    definitions = sum(len(re.findall(r'^define .*\bvoid @OSReport\(ptr[^,]*, \.\.\.\)', ir, re.M))
                      for ir in implementations)
    calls = 0
    for path in inputs:
        for line in path.read_text(encoding='utf-8').splitlines():
            if '@OSReport(' not in line:
                continue
            if re.match(r'^declare .*\bvoid @OSReport\(ptr[^,]*, \.\.\.\)', line):
                continue
            if not re.search(r'\bcall void \(ptr, \.\.\.\) @OSReport\(ptr\b', line):
                raise ValueError(f'{path.parent.name}: OSReportの可変引数ABIが一致しません')
            calls += 1
    if definitions != 1 or not calls:
        raise ValueError('OSReportの可変引数ABIを確認できません')


def check_provider_abi(implementations):
    """ゲストアドレスへ変換した後の、橋渡しと固定版の境界も照合する。"""
    reference = re.compile(r'@orre_(?:rules|mtx|upstream)_\w+\(')
    definitions, declarations = {}, []
    for text in implementations:
        for line in text.splitlines():
            if not line.startswith(('define ', 'declare ')) or not reference.search(line):
                continue
            name, signature = parse_signature(line)
            if line.startswith('declare '):
                declarations.append((name, signature))
            else:
                if name in definitions:
                    raise ValueError(f'固定版の提供元が重複しています: {name}')
                definitions[name] = signature
    for name, signature in declarations:
        if signature != definitions.get(name):
            raise ValueError(f'橋渡しと固定版のABIが一致しません: {name}')


def matrix_provider(source, quaternion_source, output):
    # 互換性を確認した本体を隔離して名前を変え、Apple固有の公開別名を外す。
    text = source.read_text(encoding='utf-8')
    main, aliases = text.split('/* C_ names the game may call: the same routines */')
    if '_C_VECDistance = _PSVECDistance' not in aliases:
        raise ValueError('固定版のベクトル距離の別名が一致しません')
    if 'colo_xd_camera_in_part()' not in main:
        raise ValueError('固定版の画角処理が一致しません')
    quaternion_text = quaternion_source.read_text(encoding='utf-8')
    _, quaternion_text = quaternion_text.split('void C_QUATLerp(')
    quaternions, _ = quaternion_text.split('/* ---------------------------------------------------------------- the rest */')
    body = main + '\nvoid C_QUATLerp(' + quaternions
    symbols = set(re.findall(r'^(?:void|u32|f32) ((?:PS|C_)\w+)\(', body, re.M))
    if not MATRIX_FUNCTIONS - {'C_VECDistance', 'orre_xd_PSMTXRotRad_i32'} <= symbols:
        raise ValueError('固定版の行列・ベクトル提供元が不足しています')
    names = ''.join(f'#define {name} orre_mtx_{name}\n' for name in sorted(symbols))
    output.write_text(names + body, encoding='utf-8')
    return output


WINDOWS_RENDERER_SOURCES = frozenset(('xd_fifo', 'xd_fifo_sdk', 'guest_bridge', 'xd_gx_matrices',
                                      'host_compat', 'xd_perf', 'extension_overlay'))
WINDOWS_RENDERER_IR = frozenset(('xd_fifo_sdk', 'host_compat', 'xd_perf'))
WINDOWS_SELECTED_IMPORTS = {
    'online.c': {'WSAGetLastError', 'WSAStartup', 'htonl', 'htons', 'ioctlsocket'},
    'netcoop.c': {'_putenv'},
    'player.c': {'_stricmp'},
    'xd_coop_player.c': {'_stricmp'},
    'language.c': {'_stat64'},
    'xd_card_provider.c': {'MoveFileExA', '_commit', '_errno', '_localtime64', '_stat64', '_time64'},
}


def build(native,zstd,output,fifo_headers=None,gameplay_audit=None,matrix=False,rules=False,sdk_name='iphoneos',
          *, windows_tools=None, renderer_ir=()):
    windows = windows_tools is not None
    if windows:
        if not fifo_headers or not matrix or not rules:
            raise ValueError('Windowsホストには固定版ポートと全SDK提供元が必要です')
        renderer_ir = {Path(path).stem: Path(path) for path in renderer_ir}
        if renderer_ir and (len(renderer_ir) != 3 or renderer_ir.keys() != WINDOWS_RENDERER_IR):
            raise ValueError('Windowsの描画ABI照合にはFIFO SDK、描画計測、ホスト互換のIRが必要です')
        if gameplay_audit and not renderer_ir:
            raise ValueError('Windowsの原作ABI照合には描画IRが必要です')
    elif sys.platform != 'darwin':
        raise RuntimeError('Apple SDKがあるMacで実行してください')
    native,zstd,output=map(lambda p:Path(p).resolve(),(native,zstd,output)); output.mkdir(parents=True,exist_ok=True)
    objects=output/'objects'; objects.mkdir(exist_ok=True)
    if windows:
        platform, minimum, cpu = 'Windows', '10', 'x86_64'
        target, target_cxx, archiver = windows_tools
        platform_flags = ['-g0', '-DORRE_WINDOWS_RUNTIME', '-U_WIN32_WINNT', '-D_WIN32_WINNT=0x0A00']
        archive_command = [*archiver, 'rcsD']
    else:
        platform, minimum, deployment = {
            'iphoneos': ('iOS', '17.4', '-miphoneos-version-min=17.4'),
            'macosx': ('macOS', '14.0', '-mmacosx-version-min=14.0'),
        }[sdk_name]
        sdk=subprocess.check_output(['xcrun','--sdk',sdk_name,'--show-sdk-path'],text=True).strip()
        clang=subprocess.check_output(['xcrun','--sdk',sdk_name,'--find','clang'],text=True).strip()
        cpu = 'arm64'
        target = target_cxx = [clang, '-arch', 'arm64', '-isysroot', sdk, deployment]
        platform_flags = []
        archive_command = ['xcrun', 'libtool', '-static', '-o']
    sources=[native/'core'/f'{n}.c' for n in ['guest_window','guest_access','runtime_core','host_clock','dvd_services','function_dispatch','extra_image','disc_reader','thread_stack','native_thread','os_threads','os_context','os_alarm','video','xfb','gx_copy','gx_geometry']]
    sources += sorted((zstd/'lib/common').glob('*.c'))+sorted((zstd/'lib/decompress').glob('*.c'))
    extra_includes=[]
    audit_sources = {}
    audit_symbols = set()
    rule_units = {}
    if fifo_headers:
        ext=Path(fifo_headers).resolve()/'ext'
        for path in ('port_headers/port_include','sms_gx/port_include','sms_gx/include','dolphin_sdk/include'):
            extra_includes+=['-isystem',ext/path]
        sources += [native/'renderer-check'/f'{name}.cpp' for name in ('xd_fifo','xd_fifo_sdk','guest_bridge','xd_gx_matrices')]
        sources += [native/'core'/name for name in ('guest_stack.c', 'guest_stack_win64.S' if windows else 'guest_stack_arm64.S')]
    if gameplay_audit or windows:
        if not fifo_headers:
            raise ValueError('戦闘拡張には固定版のポート作業コピーが必要です')
        port = Path(fifo_headers).resolve()
        upstream = port/'host/gameplay.c'
        audit_sources = {
            upstream: ['-fno-builtin', '-DCOLO_XD=1', '-Dcolo_exp_all_gain=orre_upstream_exp_all_gain',
                       '-Dcolo_exp_all_note=orre_upstream_exp_all_note'],
            native/'core/xd_gameplay_bridge.c': [],
        }
        expected = json.loads((native.parent/'cloud/dependencies.lock.json').read_text(encoding='utf-8'))
        commit = next(row['commit'] for row in expected['repositories'] if row['path']=='repos/pokemon-colosseum')
        if subprocess.check_output(['git','-C',str(port),'rev-parse','HEAD'],text=True).strip()!=commit:
            raise ValueError('戦闘拡張の固定版が一致しません')
        subprocess.run(['git','-C',str(port),'diff','--quiet','HEAD','--','host','ext/inter','ext/stb'],check=True)
        audit_symbols.update(BATTLE_GAMEPLAY)
        fifo_sdk = native/'renderer-check/xd_fifo_sdk.cpp'
        audit_sources[fifo_sdk] = []
        audit_symbols.update(FIFO_FUNCTIONS)
        if matrix:
            provider = matrix_provider(port/'host/mtx.c', port/'host/xd/sdk.c', output/'xd_matrix_provider.c')
            audit_sources[provider] = ['-std=gnu11', '-fsigned-char', '-ffp-contract=off', '-DCOLO_XD=1', '-I'+str(port/'host'),
                                       '-include', native/'core/xd_matrix_compat.h']
            audit_sources[native/'core/xd_matrix_bridge.c'] = []
            audit_sources[native/'core/xd_projection_bridge.c'] = []
            audit_symbols.update(MATRIX_FUNCTIONS)
        if rules:
            audit_sources[upstream] += [f'-D{name}={alias}' for name, alias in EXP_PANEL_RENAMES.items()]
            sources.append(inter_font_provider(port/'ext/inter/Inter-SemiBold.ttf', output/'xd_inter_font.S', coff=windows))
            gen4 = port/'host/gen4.c'
            mechanics = port/'host/mechanics.c'
            audit_sources[gen4] = ['-std=gnu11', '-DCOLO_XD=1', '-I'+str(port/'host'),
                                   '-include', native/'core/xd_rules_memory.h', '-Dcolo_low_alloc=orre_rules_low_alloc',
                                   *(f'-D{name}=orre_rules_{name}' for name in sorted(GEN4_ADAPTERS | GEN4_CALLBACKS | {'colo_gen4_sync'}))]
            renamed = MECHANICS_CALLBACKS | {'colo_mechanics_special_defense'}
            audit_sources[mechanics] = ['-std=gnu11', '-DCOLO_XD=1', '-I'+str(port/'host'),
                                        '-include', native/'core/xd_online_memory.h', '-Dcolo_gen4_sync=orre_rules_colo_gen4_sync',
                                        *(f'-D{name}=orre_rules_{name}' for name in sorted(renamed))]
            rule_units[gen4] = ((GEN4_FUNCTIONS - GEN4_ADAPTERS) | {'orre_rules_clear_memory', 'orre_rules_colo_gen4_sync'} |
                               {'orre_rules_' + name for name in GEN4_ADAPTERS},
                               {'colo_mechanics_generation', 'colo_move_category', 'colo_rules_move', 'colo_log', 'getenv', 'strcmp',
                                'colo_gen4_move_count', 'colo_gen4_move_flags',
                                'orre_rules_low_alloc', 'orre_rules_write32', 'orre_rules_write16',
                                'orre_rules_write8', 'orre_rules_read32', 'orre_rules_read16', 'orre_rules_read8',
                                'orre_rules_item_row_buffer', 'memcpy', 'colo_fatal', 'colo_fight_HSD_Rand',
                                'colo_cheat_battle_damage', 'colo_pack_form_model', 'strlen', 'strtoul'} |
                               {'orre_rules_' + name for name in GEN4_CALLBACKS})
            rule_units[mechanics] = ({'colo_mechanics_generation', 'colo_mechanics_load', 'colo_mechanics_sync', 'colo_move_category',
                                     'colo_rules_move', 'colo_rules_item', 'colo_rules_species',
                                     'colo_xd_move', 'colo_xd_item', 'colo_xd_species',
                                     'orre_rules_colo_mechanics_special_defense'},
                                    {'colo_log', 'getenv', 'malloc', 'strcmp', 'memcpy', 'memcmp', 'bcmp', 'colo_xd_move_row',
                                     'orre_rules_read8', 'orre_rules_read32', 'orre_rules_write8',
                                     'orre_rules_online_memory', 'orre_rules_colo_gen4_sync'} |
                                    {'orre_rules_' + name for name in MECHANICS_CALLBACKS})
            audit_sources[native/'core/xd_battle_rules_bridge.c'] = []
            audit_sources[native/'core/xd_battle_random.c'] = []
            audit_sources[port/'host/gen4_data.c'] = ['-std=gnu11', '-DCOLO_XD=1']
            online_flags = ['-std=gnu11', '-DCOLO_XD=1', '-I'+str(port/'ext/port_headers'),
                            '-I'+str(port/'host'), '-include', native/'core/xd_online_memory.h']
            for path, (exports, imports, renames) in ONLINE_UNITS.items():
                source = port/'host'/path
                if path == 'randomizer.c':
                    source = deck_provider(source, output/'xd_deck_provider.c')
                    exports = exports | DECK_EXPORTS
                    imports = imports + ' ' + ' '.join(sorted(DECK_IMPORTS))
                    renames = {**renames, **DECK_ADAPTERS, 'colo_deck_pokemon_rows': 'orre_rules_deck_rows'}
                audit_sources[source] = [*online_flags, *(f'-D{name}={alias}' for name, alias in renames.items())]
                rule_units[source] = (exports, set(imports.split()))
            audit_sources[native/'core/xd_online_bridge.c'] = []
            audit_sources[native/'core/xd_deck_bridge.c'] = []
            audit_symbols.update(DECK_FUNCTIONS)
            for path, (exports, imports, renames) in (FEATURE_UNITS | PACK_UNITS | PLAYER_UNITS).items():
                source = port/'host'/path
                if path == 'quickmoves.c':
                    source = quick_menu_provider(source, output/'xd_quick_menu.c')
                if path == 'exppanel.c':
                    source = exp_panel_provider(source, output/'xd_exp_panel.c')
                if path == 'coop.c':
                    source = coop_player_provider(source, output/'xd_coop_player.c')
                if path == 'starters.c':
                    source = starters_provider(source, output/'xd_starters_provider.c')
                    exports = exports | STARTERS_EXPORTS
                    imports = imports | STARTERS_IMPORTS
                    renames = {**renames, **STARTERS_ADAPTERS}
                audit_sources[source] = [*online_flags, *(f'-D{name}={alias}' for name, alias in renames.items())]
                rule_units[source] = (exports, imports)
            font = font_provider(port/'host/hdfont.c', output/'xd_font_provider.c')
            glyph = port/'host/hdtext.c'
            for source, exports, imports in ((font, FONT_EXPORTS, FONT_IMPORTS), (glyph, GLYPH_EXPORTS, GLYPH_IMPORTS)):
                audit_sources[source] = online_flags
                rule_units[source] = (exports, imports)
            audit_sources[native/'core/xd_text_bridge.c'] = []
            audit_sources[native/'core/xd_game_features.c'] = []
            audit_sources[native/'core/xd_resource_pack.c'] = []
            audit_sources[native/'core/xd_player_bridge.c'] = []
            audit_sources[native/'core/xd_starters_bridge.c'] = []
            audit_sources[native/'core/dvd_services.c'] = ['-DORRE_XD_ASSET_PACKS', '-DORRE_XD_PLAYER']
            audit_symbols.update(FEATURE_FUNCTIONS | PACK_FUNCTIONS | PLAYER_FUNCTIONS | TEXT_FUNCTIONS | STARTERS_FUNCTIONS)
            sources.append(native/'renderer-check/extension_overlay.c')
            sources.extend(port/'host'/name for name in ('mp_net.cpp', 'mp_socket.cpp'))
            audit_symbols.update(RULE_FUNCTIONS | ONLINE_FUNCTIONS | {'colo_online_team_rand'})
            thp_flags = [*extra_includes, '-std=gnu99', '-fno-strict-aliasing', '-fwrapv', '-DTARGET_PC=1', '-DGEKKO',
                         '-DNDEBUG=1', '-DVERSION_GMSE01', '-include', port/'ext/port_headers/port_compat.h']
            for path, exports in (('THPDec.c', {'THPInit', 'THPVideoDecode'}), ('THPAudio.c', {'THPAudioDecode'})):
                source = port/'ext/sms_thp'/path
                audit_sources[source] = [*thp_flags, *(f'-D{name}=orre_rules_{name}' for name in sorted(exports)),
                                         '-DDCZeroRange=orre_rules_thp_zero']
                rule_units[source] = ({'orre_rules_' + name for name in exports},
                                      {'DCFlushRange', 'orre_rules_thp_zero', 'lrintf', 'memcpy', 'memset', '__memcpy_chk'})
            audit_sources[native/'core/xd_thp.c'] = []
            audit_symbols.update(THP_FUNCTIONS)
            audit_sources[native/'core/xd_frame.c'] = ['-DORRE_XD_BATTLE_SPEED', '-DORRE_XD_ASSET_PACKS']
            audit_sources[native/'core/video.c'] = []
            audit_symbols.update(FRAME_FUNCTIONS)
            audit_sources[native/'core/xd_aram.c'] = []
            audit_symbols.update(ARAM_FUNCTIONS)
            audit_sources[native/'renderer-check/xd_perf.cpp'] = []
            audit_symbols.update(PERF_FUNCTIONS)
            card = output/'xd_card_provider.c'
            card.write_text(f'#include {json.dumps(str(port / "host/card.c"))}\n'
                            f'#include {json.dumps(str(native / "core/xd_card_mutations.c"))}\n', encoding='utf-8')
            audit_sources[card] = ['-std=gnu11', '-DCOLO_XD=1', '-I'+str(port/'host'),
                                   '-include', native/'core/xd_card_memory.h',
                                   *(f'-D{name}={alias}' for name, alias in CARD_RENAMES.items())]
            rule_units[card] = (CARD_EXPORTS, CARD_IMPORTS)
            audit_sources[native/'core/xd_card_bridge.c'] = []
            audit_symbols.update(CARD_FUNCTIONS)
            audit_sources[native/'core/xd_locked_cache.c'] = []
            audit_symbols.update(LOCKED_CACHE_FUNCTIONS)
            audit_sources[native/'core/xd_gs_threads.c'] = []
            sources.append(native/'core'/('xd_gs_context_win64.S' if windows else 'xd_gs_context_arm64.S'))
            audit_symbols.update(GS_THREAD_FUNCTIONS)
            audit_sources[native/'core/xd_cxx_compat.c'] = []
            audit_symbols.add('__copy')
            audit_sources[native/'core/xd_pad.c'] = ['-DORRE_XD_BATTLE_SPEED']
            audit_sources[native/'core/xd_serial.c'] = []
            if not windows:
                audit_sources[native/'core/xd_pad_apple.m'] = []
            audit_symbols.update(PAD_FUNCTIONS)
            audit_sources[native/'core/xd_dsp.c'] = []
            audit_symbols.update(DSP_FUNCTIONS | {'colo_volume_group'})
            settings = port/'host/settings.c'
            audit_sources[settings] = online_flags
            rule_units[settings] = ({'colo_volume_master', 'colo_volume_group'}, {'getenv', 'atoi', 'strtol', 'colo_log'})
            audit_sources[native/'core/xd_ai.c'] = []
            if windows:
                sources.append(native/'core/xd_win64_format.c')
            else:
                audit_sources[native/'core/xd_ai_apple.c'] = []
            audit_symbols.update(AI_FUNCTIONS)
            audit_sources[native/'core/xd_hsd_class.c'] = []
            audit_symbols.update(HSD_FUNCTIONS)
            battle_speed = port/'host/battlespeed.c'
            audit_sources[battle_speed] = online_flags
            rule_units[battle_speed] = (BATTLE_CLOCK_FUNCTIONS | {'colo_battle_speed_frame'}, {
                'colo_time_ticks', 'getenv', 'colo_log', 'GXPC_FrameCount', 'colo_retrace_count', 'colo_clock_tenths',
                'windowGetActiveID', 'colo_fps', 'GXPC_SkipNextPresent', 'colo_fast_forward', 'strcmp', 'strtod', 'atof', 'bcmp',
            })
            audit_sources[native/'core/xd_battle_clock.c'] = []
            audit_symbols.update(BATTLE_CLOCK_FUNCTIONS)
            audit_sources[native/'core/xd_console_control.c'] = []
            audit_sources[native/'core/os_threads.c'] = []
            audit_symbols.update(CONSOLE_CONTROL_FUNCTIONS)
            interpreter = interpreter_provider(port/'host/ppcint.c', output/'xd_rel_interpreter.c')
            audit_sources[interpreter] = [*online_flags, '-include', native/'core/xd_rel_memory.h']
            rule_units[interpreter] = ({'orre_rules_rel_execute'}, {
                'colo_fatal', 'colo_log', 'getenv', 'orre_rules_rel_instruction', 'orre_rules_rel_branch',
                'orre_rules_read8', 'orre_rules_read16', 'orre_rules_read32',
                'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32',
            })
            audit_sources[native/'core/xd_rel.c'] = []
            audit_sources[native/'core/xd_rel_dispatch.c'] = []
            audit_symbols.update(REL_FUNCTIONS)
        audit_sources[native/'renderer-check/host_compat.cpp'] = []
        audit_sources[native/'core/xd_calendar.c'] = []
        audit_sources[native/'core/xd_heap_log.c'] = []
        audit_sources[native/'core/runtime_core.c'] = []
        audit_symbols.update(HOST_COMPAT_FUNCTIONS)
        # 同じ固定版の描画部が任意のリソースを探す入口。既存の描画検査でもこの提供元を使う。
        if not windows:
            audit_sources[port/'host/bundle.c'] = ['-std=gnu11']
        sources += [source for source in audit_sources if source not in sources]
    elif matrix or rules:
        raise ValueError('追加の接続には原作のABI照合が必要です')
    if windows:
        renderer = native/'renderer-check'
        sources = [source for source in sources if not (source.parent == renderer and source.stem in WINDOWS_RENDERER_SOURCES)]
    rows=[]; files=[]
    def run(command):
        r=subprocess.run(list(map(str,command)),capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=90)
        if r.returncode: raise RuntimeError(r.stdout+r.stderr)
        return r.stdout
    def emit_ir(command, source, output):
        if windows:
            # Zig handles a bare output dash as a filename.
            run([*command, '-S', '-emit-llvm', source, '-o', output])
            return output.read_text(encoding='utf-8')
        return run([*command, '-S', '-emit-llvm', source, '-o', '-'])

    audit_ir = []
    for source in sources:
        name=source.parent.name+'_'+source.stem+'.o'; obj=objects/name
        flags=['-Wall','-Wextra','-Werror'] if source.parent.name=='core' else []
        flags += {'.cpp':['-std=c++17',*extra_includes],'.c':['-std=c11'],'.S':[],'.m':['-std=c11','-fobjc-arc']}[source.suffix]
        compiler = target_cxx if source.suffix == '.cpp' else target
        command = [*compiler, '-O2', *platform_flags,
             '-DORRE_RUNTIME_BUILD','-DZSTD_DISABLE_ASM','-DZSTD_LEGACY_SUPPORT=0','-Wno-deprecated-declarations',
             *flags,*audit_sources.get(source,[]),'-I'+str(native/'core'),'-I'+str(zstd/'lib')]
        if source in rule_units:
            exports, imports = rule_units[source]
            if windows:
                imports = imports | WINDOWS_SELECTED_IMPORTS.get(source.name, set())
            llvm = emit_ir(command, source, obj.with_suffix('.ll'))
            if source.name == 'gen4.c':
                llvm = add_memory_reset(llvm)
            selected = objects/(source.stem+'-selected.ll')
            selected.write_text(select_rules(llvm, exports), encoding='utf-8')
            ir_command = [*target, '-O2', *(['-g0'] if windows else ['-x', 'ir'])]
            optimized = emit_ir(ir_command, selected, obj.with_suffix('.optimized.ll'))
            try:
                check_selected_rules(optimized, exports, imports)
            except ValueError as error:
                raise ValueError(f'{source.name}: {error}') from error
            selected.write_text(optimized, encoding='utf-8')
            audit_ir.append(optimized)
            run([*ir_command,'-c',selected,'-o',obj])
        else:
            if source in audit_sources:
                audit_ir.append(emit_ir(command, source, obj.with_suffix('.ll')))
            run([*command,'-c',source,'-o',obj])
        files.append(obj)
        rows.append({'名前':name,'SHA256':hashlib.sha256(obj.read_bytes()).hexdigest(),
                     'ソース':(source.relative_to(native).as_posix() if source.is_relative_to(native)
                               else 'port/host/mtx.c + port/host/xd/sdk.c' if source.name == 'xd_matrix_provider.c'
                               else 'port/host/card.c + core/xd_card_mutations.c' if source.name == 'xd_card_provider.c'
                               else 'port/host/ppcint.c' if source.name == 'xd_rel_interpreter.c'
                               else 'port/host/quickmoves.c' if source.name == 'xd_quick_menu.c'
                               else 'port/host/exppanel.c' if source.name == 'xd_exp_panel.c'
                               else 'port/ext/inter/Inter-SemiBold.ttf' if source.name == 'xd_inter_font.S'
                               else 'port/host/coop.c' if source.name == 'xd_coop_player.c'
                               else 'port/host/hdfont.c' if source.name == 'xd_font_provider.c'
                               else 'port/host/randomizer.c' if source.name == 'xd_deck_provider.c'
                               else 'port/host/starters.c' if source.name == 'xd_starters_provider.c'
                               else source.relative_to(port).as_posix() if (gameplay_audit or windows) and source.is_relative_to(port)
                               else 'zstd/lib/'+source.parent.name+'/'+source.name),
                     'ソースSHA256':hashlib.sha256(source.read_bytes()).hexdigest()})
    if gameplay_audit:
        if windows:
            for path in renderer_ir.values():
                ir = path.read_text(encoding='utf-8')
                check_windows_ir(ir, path)
                audit_ir.append(ir)
            inputs = sorted(Path(gameplay_audit).glob('*/ios.ll'))
            for path in inputs:
                check_windows_ir(path.read_text(encoding='utf-8'), path)
        else:
            inputs = sorted(Path(gameplay_audit).glob('*/ios.ll'))
        check_abi(inputs, audit_ir, audit_symbols,
                  GAME_CALLBACKS | ONLINE_CALLBACKS | FEATURE_CALLBACKS | PACK_CALLBACKS | PLAYER_CALLBACKS |
                  DSP_CALLBACKS | BATTLE_CLOCK_CALLBACKS | DECK_ADAPTERS.keys() | STARTERS_CALLBACKS |
                  {'hsdIsDescendantOf', '_Z27GSgfxGPUSetDrawSyncCallbackPFvtE'} if rules else (),
                  indirect={PERF_SYNC_SETTER: PERF_SYNC_SIGNATURE} if rules else None, windows=windows)
        check_report_abi(inputs, audit_ir)
    if gameplay_audit or windows:
        check_provider_abi(audit_ir)
    library = output/('libOrreWindowsRuntime.a' if windows else 'libOrreRuntime.a')
    if windows:
        # Archive updates otherwise keep objects removed from the current source selection.
        temporary = library.with_suffix('.tmp.a')
        temporary.unlink(missing_ok=True)
        for path in files:
            if path.read_bytes()[:2] != b'\x64\x86':
                raise ValueError(f'Windows x64 COFFオブジェクトではありません: {path.name}')
        run([*archive_command, temporary, *files])
        temporary.replace(library)
        symbols = []
    else:
        run([*archive_command, library, *files])
        symbols=sorted({line for line in run(['xcrun','nm','-gUj',library]).splitlines() if re.fullmatch(r'_[\w.$]+',line)})
    report={'対象':'自作の協調OSスレッド・アラーム・文脈情報・VI通知・XFB色変換・EFBコピー・頂点列読取と固定版Zstandard。ゲーム処理の実行権は常に一つ。ゲーム本体とROMは含まない',
            'CPU':cpu,'プラットフォーム':platform,'最低OS':minimum,'SHA256':hashlib.sha256(library.read_bytes()).hexdigest(),
            'バイト数':library.stat().st_size,'オブジェクト':rows,'定義シンボル':symbols,'XD FIFOアダプター':bool(fifo_headers) and not windows,
            '戦闘拡張の型照合済み関数':sorted(BATTLE_GAMEPLAY) if gameplay_audit else [],
            '行列・ベクトルの型照合済み関数':sorted(MATRIX_FUNCTIONS) if matrix else [],
            '戦闘ルールの型照合済み関数':sorted(RULE_FUNCTIONS) if rules else [],
            '通信対戦の型照合済み関数':sorted(ONLINE_FUNCTIONS) if rules else [],
            '動画デコーダーの型照合済み関数':sorted(THP_FUNCTIONS) if rules else [],
            '描画時間の型照合済み関数':sorted(FRAME_FUNCTIONS) if rules else [],
            'ARAMの型照合済み関数':sorted(ARAM_FUNCTIONS) if rules else [],
            '描画計測の型照合済み関数':sorted(PERF_FUNCTIONS) if rules else [],
            'メモリーカードの型照合済み関数':sorted(CARD_FUNCTIONS) if rules else [],
            'TM・初期経験値の型照合済み関数':sorted(TM_FUNCTIONS) if rules else [],
            'スナッチ・色違いの型照合済み関数':sorted(SHADOW_FUNCTIONS) if rules else [],
            'カードの拡張印の型照合済み関数':sorted(SAVE_STAMP_FUNCTIONS) if rules else [],
            '対戦メニューの型照合済み関数':sorted(QUICK_MENU_FUNCTIONS) if rules else [],
            '経験値パネルの型照合済み関数':sorted(EXP_PANEL_RENAMES.values()) if rules else [],
            'ポケスポット・モデルの型照合済み関数':sorted(PACK_FUNCTIONS) if rules else [],
            '主人公・対戦モデルの型照合済み関数':sorted(PLAYER_FUNCTIONS) if rules else [],
            'ロックドキャッシュの型照合済み関数':sorted(LOCKED_CACHE_FUNCTIONS) if rules else [],
            'GS協調スレッドの型照合済み関数':sorted(GS_THREAD_FUNCTIONS) if rules else [],
            '入力・シリアルの型照合済み関数':sorted(PAD_FUNCTIONS) if rules else [],
            'RELの型照合済み関数':sorted(REL_FUNCTIONS) if rules else [],
            'DSPの型照合済み関数':sorted(DSP_FUNCTIONS) if rules else [],
            '音声DMAの型照合済み関数':sorted(AI_FUNCTIONS) if rules else [],
            'ホスト互換の型照合済み関数':sorted(HOST_COMPAT_FUNCTIONS) if gameplay_audit else [],
            '制限':'頂点列は位置と色、NOPと基本プリミティブのみ。CP/BP/XF、原作の行列/TEV/テクスチャーは未対応。EFBコピーは等倍・非AA・ガンマ1.0・プログレッシブに限定。BT.601色変換はソフトウェア方針。実機の全画素形式・丸めは未再現。VIは公称周期の通知と基本バッファー切替まで。物理走査線、3D/GX描画、非協調の割り込み、PowerPC機械レジスター再現、OSCancelThread、優先度継承、音声・入力・保存・ゲーム起動は未実装。標準SDK/libC参照は最終アプリのリンクで解決する'}
    if windows:
        report = {'対象': 'Windows用の共通SDK提供元、メモリーカード、固定版Zstandard',
                  'CPU': cpu, 'プラットフォーム': platform, '最低OS': minimum,
                  'SHA256': hashlib.sha256(library.read_bytes()).hexdigest(),
                  'バイト数': library.stat().st_size, 'オブジェクト': rows,
                  'ABI照合済み関数': sorted(audit_symbols) if gameplay_audit else [],
                  '固定版の公開関数と参照を照合した単位': sorted(path.name for path in rule_units),
                  '描画・入出力': 'Windows用SDL/OpenGLの提供元を最終リンクで使用する'}
    (output/'runtime-manifest.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    shutil.copyfile(native/'LICENSE',output/'LICENSE'); shutil.copyfile(zstd/'ZSTD_LICENSE.txt',output/'ZSTD_LICENSE.txt')
    if rules:
        shutil.copyfile(port/'ext/inter/LICENSE.txt', output/'Inter-LICENSE.txt')
    print(json.dumps({k:v for k,v in report.items() if k not in ('オブジェクト','定義シンボル')},ensure_ascii=False,indent=2))


def check_windows_ir(ir, path):
    if not re.search(r'^target triple = "x86_64-[^"]*windows-gnu"\s*$', ir, re.M):
        raise ValueError(f'Windows x64 GNUのIRではありません: {path.name}')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['native','zstd','output']:p.add_argument('--'+name,required=True)
    p.add_argument('--fifo-headers', help='固定版ポートのSDKヘッダーを使ってXD FIFOアダプターも加える')
    p.add_argument('--gameplay-audit', help='固定版の戦闘拡張を追加し、原作IRとABIを照合する')
    p.add_argument('--matrix', action='store_true', help='原作IRとABIを照合して行列・ベクトルを追加する')
    p.add_argument('--rules', action='store_true', help='原作IRとABIを照合して戦闘ルールを追加する')
    p.add_argument('--sdk', choices=('iphoneos', 'macosx'), default='iphoneos')
    a=p.parse_args();build(a.native,a.zstd,a.output,a.fifo_headers,a.gameplay_audit,a.matrix,a.rules,a.sdk)
