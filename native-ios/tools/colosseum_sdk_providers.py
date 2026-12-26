"""共有のCランタイムをGC6E01の宣言・呼び出しと照合して厳格リンク診断に加える。"""
import hashlib
import re
import subprocess

from colosseum_audio_volume import SETTINGS_SHA256, VOLUME_ABI, build_volume_ir, check_volume_calls
from colosseum_boot_providers import CARD_INIT_UNIT, bind_unmounted_card
from colosseum_boot_trace import EARLY_OS_SITES, add_boot_trace
from colosseum_error_abi import (DECREMENTER_ABI, DECREMENTER_RETURN, DECREMENTER_RETURN_ABI, DECREMENTER_SETTER,
                                 ERROR_ADAPTER, SETTER_ABI as ERROR_SETTER_ABI, normalize_decrementer_return,
                                 normalize_error_handler)
from colosseum_g1_hooks import (GAPP_UNIT, OPTIONAL_HOOKS, SCRIPT_UNITS, STOCK_CALLS, bind_gapp_dispatch, bind_gapp_retrace,
                                remove_unavailable_optional_hooks, restore_retail_script_dispatch, select_retail_calls)
from colosseum_input_abi import (INPUT_UNITS, MOTOR_PROVIDER, RESET_PROVIDER, normalize_input_abi,
                                normalize_motor_abi, normalize_pad_probe, normalize_pad_reset)
from colosseum_matrix_providers import (G1_MATRICES, INVERSE_VOID_UNITS, LEGACY_UNIT, PROJECTIONS, check_g1_matrix_provider,
                                        check_projection_provider, normalize_inverse_calls, normalize_projection_abi,
                                        normalize_collision_vectors, normalize_vector_declarations, projection_provider,
                                        VEC_COLLISION_UNIT)
from colosseum_message_queue import (OS_SOURCE_SHA256, QUEUE_CALLS, QUEUE_INIT, QUEUE_INIT_ABI,
                                     message_queue_impl, verify_queue_calls)
from colosseum_thread_abi import (ADAPTERS as THREAD_ADAPTERS, CALLERS as THREAD_CALLERS,
                                  JOIN_RESULT_ABI, JOIN_RESULT_UNIT, normalize_join_result, normalize_thread_abi)
from extra_data import replace_symbols
from symbol_bindings import Scalar, Signature, parse_signature
from xd_static_tools import compiler_include


SDK_SOURCES = ('guest_window', 'guest_access', 'runtime_core', 'host_clock',
               'xd_aram', 'xd_ai', 'function_dispatch', 'extra_image', 'colosseum_sdk_abi')
OS_UTILITY_SOURCES = ('xd_locked_cache', 'xd_calendar', 'xd_console_control', 'os_threads',
                      'native_thread', 'thread_stack', 'colosseum_thread_abi', 'colosseum_memory_protection',
                      'colosseum_stack_trace', 'colosseum_exception', 'colosseum_heap_check')
INPUT_SOURCES = ('xd_pad', 'xd_serial')
HOST_ONLY_PAD = frozenset(('orre_touch_pad_snapshot', 'orre_touch_pad_set_state', 'orre_touch_pad_sample'))
RESTORE = 'OSRestoreInterrupts'
RESTORE_VOID = 'orre_gc6e01_OSRestoreInterrupts_void'
VOID_UNITS = frozenset(('game_fsys_fsys_file_candidate_8017C414', 'game_gs_range_8017A814_suffix',
                        'game_menu_menu_exact_8007B6D8'))
VOID_ABI = Signature(Scalar('void'), (Scalar('i32'),))
NAME = re.compile(r'@([-\w.$]+)\(')
LOCAL = re.compile(r'\b(?:internal|private|available_externally)\b')
MI_UNIT = 'game_main_tail'
MI_FUNCTION = 'OSProtectRange'
MI_ABI = Signature(Scalar('void'), (Scalar('i32'),) * 4)
MI_CALLER = 'fn_80006250'
MI_CALLS = [(0, 0, -2147483648, 3), (1, -2122317824, 25165824, 3)]
MI_REFERENCE = re.compile(r'@"?OSProtectRange"?(?![-\w.$])')
MI_CALL = re.compile(r'\s+call void @OSProtectRange\(i32 noundef (-?\d+), i32 noundef (-?\d+), '
                     r'i32 noundef (-?\d+), i32 noundef (-?\d+)\) #\d+')

STACK_POINTER = 'OSGetStackPointer'
STACK_POINTER_ABI = Signature(Scalar('i32'), ())
STACK_POINTER_UNIT = 'game_main_tail'
STACK_POINTER_CALLER = 'fn_800060F0'
STACK_POINTER_REFERENCE = re.compile(r'@"?OSGetStackPointer"?(?![-\w.$])')


def verify_stack_pointer_calls(unit, ir):
    declarations = calls = 0
    caller = None
    for line in ir.splitlines():
        if line.startswith('define '):
            match = NAME.search(line)
            caller = match[1] if match else None
        elif line == '}':
            caller = None
        match = STACK_POINTER_REFERENCE.search(line)
        if not match:
            continue
        if unit != STACK_POINTER_UNIT or parse_signature(line) != (STACK_POINTER, STACK_POINTER_ABI):
            raise ValueError(f'{unit}: 固定版のスタック診断の単位またはABIが一致しません')
        if line.startswith('declare ') and not caller:
            declarations += 1
        elif caller == STACK_POINTER_CALLER and re.fullmatch(r'\s*%[-\w.$]+ = call i32 ', line[:match.start()]):
            calls += 1
        else:
            raise ValueError(f'{unit}: 固定版のスタック診断の呼び出し位置が一致しません')
    if unit == STACK_POINTER_UNIT and (declarations, calls) != (1, 1):
        raise ValueError(f'{unit}: 固定版のスタック診断の呼び出し数が一致しません')


def verify_memory_protection_calls(unit, ir):
    calls = []
    declarations = 0
    caller = None
    for line in ir.splitlines():
        if line.startswith('define '):
            match = NAME.search(line)
            caller = match[1] if match else None
        elif line == '}':
            caller = None
        if not MI_REFERENCE.search(line):
            continue
        if unit != MI_UNIT or parse_signature(line) != (MI_FUNCTION, MI_ABI):
            raise ValueError(f'{unit}: 固定版のメモリー保護の単位またはABIが一致しません')
        if line.startswith('declare ') and not caller:
            declarations += 1
        else:
            call = MI_CALL.fullmatch(line)
            if caller != MI_CALLER or not call:
                raise ValueError(f'{unit}: メモリー保護の呼び出し元または引数が一致しません')
            calls.append(tuple(map(int, call.groups())))
    if unit == MI_UNIT and (declarations != 1 or calls != MI_CALLS):
        raise ValueError(f'{unit}: 固定版のメモリー保護の2呼び出しが一致しません')


def check_imports(units, exports):
    names = re.compile(r'@(' + '|'.join(re.escape(name) for name in sorted(exports)) + r')\b(?![-\w.$])')
    rewrites, imports = {}, set()
    for unit, text in units:
        rewrite = False
        for line in text.splitlines():
            matches = list(names.finditer(line))
            if not matches:
                continue
            if len(matches) != 1:
                raise ValueError(f'{unit}: ランタイム関数を一意に照合できません')
            match = matches[0]
            name = match[1]
            if not (line.startswith('declare ') or re.search(r'\bcall\b', line[:match.start()])):
                raise ValueError(f'{unit}: ランタイム関数の参照形式が一致しません: {name}')
            called, signature = parse_signature(line)
            if called != name:
                raise ValueError(f'{unit}: ランタイム呼び出し先が一致しません: {name}')
            if name == RESTORE and unit in VOID_UNITS:
                if signature != VOID_ABI:
                    raise ValueError(f'{unit}: 戻り値なしの割り込み復帰ABIが一致しません')
                rewrite = True
            elif signature != exports[name]:
                raise ValueError(f'{unit}: ランタイムの宣言または呼び出しABIが一致しません: {name}')
            imports.add(RESTORE_VOID if name == RESTORE and unit in VOID_UNITS else name)
        if rewrite:
            rewrites[unit] = replace_symbols(text, {RESTORE: RESTORE_VOID})
    if rewrites.keys() != VOID_UNITS:
        raise ValueError('固定版の戻り値なしの割り込み復帰呼び出しの単位が一致しません')
    return rewrites, sorted(imports)


def build_sdk_providers(units, output, clang, core, headers, *, video=False, inputs=False, os_utilities=False,
                        matrix_host=None, volume_port=None, message_queue_host=None):
    headers = headers.resolve()
    if not (headers / 'mach/mach.h').is_file() or not (headers / 'stdlib.h').is_file():
        raise ValueError('Darwinのmach/mach.hとstdlib.hを含むヘッダーを指定してください')
    compiler = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2']
    flags = ['-DORRE_RUNTIME_BUILD', '-std=c11', '-ffreestanding', '-nostdinc',
             '-isystem', str(compiler_include(clang)), '-isystem', str(headers), '-I' + str(core)]
    exports, provider_objects = {}, []
    ir_dir = output / 'runtime-providers'
    ir_dir.mkdir(exist_ok=True)
    g1_matrix = bool(matrix_host and volume_port)
    sources = SDK_SOURCES
    if video or os_utilities:
        sources += ('os_context',)
    if video:
        sources += ('video',)
    if inputs:
        sources += INPUT_SOURCES
    if os_utilities:
        sources += OS_UTILITY_SOURCES
    if g1_matrix:
        sources += ('colosseum_g1_hooks', 'colosseum_title_trace', 'xd_gs_threads', 'xd_dsp')
    if message_queue_host:
        message_queue_impl(message_queue_host / 'os.c', ir_dir / 'colosseum_message_queue_pinned.inc')
        sources += ('colosseum_message_queue',)
    if matrix_host:
        projection = projection_provider(matrix_host / 'mtx.c', ir_dir / 'colosseum_projection.c', g1=g1_matrix)
        sources += ('xd_matrix_bridge', projection.stem)
    for unit in sources:
        source, ir, obj = core / (unit + '.c'), ir_dir / (unit + '.ll'), ir_dir / (unit + '.o')
        options = []
        if unit == 'colosseum_stack_trace':
            options = ['-fno-omit-frame-pointer', '-mno-omit-leaf-frame-pointer']
        elif g1_matrix and unit == 'xd_gs_threads':
            options = ['-DORRE_GC6E01_GS_THREADS', '-D_DARWIN_C_SOURCE']
        elif g1_matrix and unit == 'xd_aram':
            options = ['-DORRE_GC6E01_COMPLETIONS']
        elif g1_matrix and unit == 'xd_dsp':
            options = ['-DORRE_GC6E01_DSP']
        elif unit == 'colosseum_message_queue':
            options = ['-I' + str(ir_dir)]
        elif matrix_host and unit == 'xd_matrix_bridge':
            options = ['-DORRE_GC6E01_G1_MATRIX' if g1_matrix else '-DORRE_GC6E01_PROJECTION_ONLY']
        elif matrix_host and unit == projection.stem:
            source = projection
            options = ['-std=gnu11', '-DCOLO_XD=0', '-I' + str(matrix_host), '-include', core / 'xd_matrix_compat.h']
        subprocess.run([*compiler, *flags, *options, '-Wall', '-Wextra', '-Werror', '-S', '-emit-llvm', source, '-o', ir], check=True)
        provider_objects.append(obj)
        if matrix_host and unit == projection.stem:
            # The host matrices are private to the bridge. Verify their signatures separately below.
            continue
        text = ir.read_text(encoding='utf-8')
        if unit == 'guest_window' and not re.search(r'^@orre_guest_base = (?:local_unnamed_addr )?global i64 0, align 8$', text, re.M):
            raise ValueError('ゲストメモリー基点の型が一致しません')
        for line in text.splitlines():
            match = NAME.search(line) if line.startswith('define ') else None
            if not match or LOCAL.search(line[:match.start()]):
                continue
            if unit == 'xd_pad' and match[1] in HOST_ONLY_PAD:
                continue
            try:
                name, signature = parse_signature(line)
            except ValueError as error:
                raise ValueError(f'GC6E01 共有ABI {unit}/{match[1]}: {error}') from error
            if name in exports:
                raise ValueError('ランタイムの関数提供元が重複しています: ' + name)
            exports[name] = signature
    if exports.get(RESTORE_VOID) != VOID_ABI:
        raise ValueError('戻り値なしの割り込み復帰の提供元が一致しません')
    thread_exports = {f'orre_gc6e01_{name}_{suffix}': abi for (name, suffix), abi in THREAD_ADAPTERS.items()}
    if os_utilities and (any(exports.get(name) != abi for name, abi in thread_exports.items()) or
                         (THREAD_CALLERS.keys() | {JOIN_RESULT_UNIT}) - units.keys() or
                         exports.get('OSJoinThread') != JOIN_RESULT_ABI):
        raise ValueError('固定版のスレッドの提供元または呼出元が一致しません')
    if os_utilities and (exports.get(MI_FUNCTION) != MI_ABI or MI_UNIT not in units):
        raise ValueError('固定版のメモリー保護の提供元または呼出元が一致しません')
    if os_utilities and (exports.get(STACK_POINTER) != STACK_POINTER_ABI or STACK_POINTER_UNIT not in units):
        raise ValueError('固定版のスタック診断の提供元または呼出元が一致しません')
    if os_utilities and exports.get(ERROR_ADAPTER) != ERROR_SETTER_ABI:
        raise ValueError('固定版の例外処理登録の提供元が一致しません')
    if os_utilities and (exports.get(DECREMENTER_SETTER) != DECREMENTER_ABI or
                         exports.get(DECREMENTER_RETURN) != DECREMENTER_RETURN_ABI):
        raise ValueError('固定版のDecrementer例外登録の提供元が一致しません')
    if message_queue_host and (exports.get(QUEUE_INIT) != QUEUE_INIT_ABI or QUEUE_CALLS.keys() - units.keys()):
        raise ValueError('固定版のメッセージキュー初期化の提供元または呼出元が不足しています')
    if matrix_host:
        check = check_g1_matrix_provider if g1_matrix else check_projection_provider
        check(*(path.read_text(encoding='utf-8') for path in (
            ir_dir / 'xd_matrix_bridge.ll', projection.with_suffix('.ll'))))
    if volume_port:
        if exports.keys() & VOLUME_ABI.keys():
            raise ValueError('音量関数の提供元が重複しています')
        volume = build_volume_ir(volume_port, ir_dir / 'colosseum-audio-volume.ll', compiler, flags)
        check_volume_calls((ir_dir / 'xd_ai.ll').read_text(encoding='utf-8'), {'colo_volume_master': 1})
        exports.update(VOLUME_ABI)
        provider_objects.append(volume.with_suffix('.o'))

    normalized = {}
    volume_group_unit = 'port_musyx_dsp'

    def contents():
        for unit, (path, expected_hash) in units.items():
            data = path.read_bytes()
            if hashlib.sha256(data).hexdigest() != expected_hash:
                raise ValueError('リンク対象IRのハッシュが一致しません: ' + unit)
            text = data.decode('utf-8')
            if message_queue_host:
                verify_queue_calls(unit, text)
            if volume_port and unit == volume_group_unit:
                check_volume_calls(text, {'colo_volume_group': 1})
            if inputs:
                text = normalize_motor_abi(unit, text)
                if unit == 'game_input_input':
                    text = normalize_pad_probe(normalize_pad_reset(text))
                if unit in INPUT_UNITS:
                    text = normalize_input_abi(unit, text)
                    normalized[unit] = text
            if os_utilities and unit in THREAD_CALLERS:
                text = normalize_thread_abi(unit, text)
                normalized[unit] = text
            if os_utilities and unit == JOIN_RESULT_UNIT:
                text = normalized[unit] = normalize_join_result(text)
            if os_utilities:
                verify_memory_protection_calls(unit, text)
                verify_stack_pointer_calls(unit, text)
                normalized_error = normalize_error_handler(unit, text)
                if normalized_error != text:
                    text = normalized[unit] = normalized_error
                decremented = normalize_decrementer_return(unit, text)
                if decremented != text:
                    text = normalized[unit] = decremented
                if unit == MI_UNIT:
                    text = normalized[unit] = add_boot_trace(text, EARLY_OS_SITES)
            if matrix_host and unit == LEGACY_UNIT:
                text = normalize_projection_abi(unit, text)
                normalized[unit] = text
            if g1_matrix and unit in OPTIONAL_HOOKS:
                text = normalized[unit] = remove_unavailable_optional_hooks(unit, text)
            if g1_matrix and unit == CARD_INIT_UNIT:
                text = normalized[unit] = bind_unmounted_card(text)
            if g1_matrix and unit == GAPP_UNIT:
                text = normalized[unit] = bind_gapp_retrace(bind_gapp_dispatch(text))
            if g1_matrix and unit in STOCK_CALLS:
                text = normalized[unit] = select_retail_calls(unit, text)
            if g1_matrix and unit in SCRIPT_UNITS:
                text = normalized[unit] = restore_retail_script_dispatch(unit, text)
            if g1_matrix and unit == 'game_gs_math_vec':
                text = normalized[unit] = normalize_vector_declarations(unit, text)
            if g1_matrix and unit == VEC_COLLISION_UNIT:
                text = normalized[unit] = normalize_collision_vectors(text)
            if g1_matrix and unit in INVERSE_VOID_UNITS:
                text = normalized[unit] = normalize_inverse_calls(unit, text)
            yield unit, text

    rewritten, imports = check_imports(contents(), exports)
    if inputs and (normalized.keys() & INPUT_UNITS != INPUT_UNITS or
                   not {MOTOR_PROVIDER, RESET_PROVIDER}.issubset(imports)):
        raise ValueError('固定版の入力呼び出しを照合する単位が足りません')
    if matrix_host and (LEGACY_UNIT not in normalized or PROJECTIONS.keys() - imports):
        raise ValueError('固定版の投影行列の呼び出しを照合できません')
    if g1_matrix and G1_MATRICES - set(imports):
        raise ValueError('固定版G1の行列・ベクトルの呼出が不足しています')
    if volume_port and (volume_group_unit not in units or 'colo_volume_group' not in imports):
        raise ValueError('固定版のMusyXの音量呼び出しを照合できません')
    options = ['-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c']
    for path in provider_objects:
        subprocess.run([*compiler, *options, path.with_suffix('.ll'), '-o', path], check=True)
    if g1_matrix:
        context_switch = ir_dir / 'xd_gs_context_arm64.o'
        subprocess.run([*compiler, '-c', core / 'xd_gs_context_arm64.S', '-o', context_switch], check=True)
        provider_objects.append(context_switch)
    replacements = {}
    for unit, text in {**normalized, **rewritten}.items():
        ir, obj = ir_dir / (unit + '.ll'), ir_dir / (unit + '.o')
        ir.write_text(text, encoding='utf-8')
        subprocess.run([*compiler, *options, ir, '-o', obj], check=True)
        replacements[unit] = obj
    summary = {'provider_units': list(sources), 'checked_imports': imports,
               'typed_adapter_units': sorted(rewritten), 'guest_base': 'orre_guest_base'}
    if inputs:
        summary['normalized_input_units'] = sorted(normalized.keys() & INPUT_UNITS)
    if matrix_host:
        summary['matrix_projection_imports'] = sorted(PROJECTIONS)
    if os_utilities:
        summary['thread_adapter_imports'] = sorted(thread_exports)
        summary['thread_adapter_units'] = sorted(THREAD_CALLERS)
        summary['memory_protection'] = {'unit': MI_UNIT, 'caller': MI_CALLER,
                                        'checked_calls': len(MI_CALLS), 'read_write_only': True}
        summary['stack_pointer'] = {'unit': STACK_POINTER_UNIT, 'caller': STACK_POINTER_CALLER,
                                    'checked_calls': 1, 'return_addresses': 'native_image_offsets'}
    if volume_port:
        summary['audio_volume'] = {'source': 'host/settings.c', 'source_sha256': SETTINGS_SHA256,
                                   'exports': sorted(VOLUME_ABI), 'call_counts': {'xd_ai': 1, volume_group_unit: 1}}
    if message_queue_host:
        summary['message_queue_init'] = {'source': 'host/os.c', 'source_sha256': OS_SOURCE_SHA256,
                                         'checked_calls': {unit: len(calls) for unit, calls in QUEUE_CALLS.items()}}
    return replacements, provider_objects, summary
