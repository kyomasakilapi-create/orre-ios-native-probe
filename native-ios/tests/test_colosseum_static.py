"""ROM不要のGC6E01静的接続に使う合成入力。"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from audit_colosseum_gxvi import collect_imports
from build_colosseum_aliases import bindings
from build_colosseum_registry import rel_layout_source, retained_dol_registry
from build_colosseum_rel_hooks import adapt_rel_resources
from build_extra_pool import HSD_CLASS_DUPLICATE, bind_colosseum_extra_class, scope_colosseum_class_initializer
from colosseum_boot_providers import bind_early_clear, bind_floor_table
from colosseum_gx_state import adapt_imports
from colosseum_input_abi import normalize_input_abi, normalize_pad_reset
from colosseum_matrix_providers import LEGACY_UNIT as PROJECTION_UNIT, normalize_projection_abi
from colosseum_sdk_providers import RESTORE, RESTORE_VOID, VOID_UNITS, check_imports
from colosseum_thread_abi import normalize_thread_abi
from colosseum_boot_callbacks import (BOOT_CALLBACKS, GS_EXIT_ADDRESS, GS_EXIT_UNIT, HSD_STATE_ADDRESS,
                                      HSD_MEMORY_CALLBACKS, HSD_MEMORY_TABLE, check_hsd_memory_dispatch,
                                      check_hsd_memory_registration, check_hsd_memory_setter,
                                      HSD_STATE_CALLBACKS, HSD_STATE_UNIT, check_boot_callbacks,
                                      check_boot_registration_sites, check_hsd_class_slots, check_state_table_source)
from colosseum_g1_hooks import GAPP_LOOPS, bind_gapp_dispatch, bind_gapp_retrace
from colosseum_ipa_registry import REQUIRED_ENTRIES
from extra_data import ExtraPool, FUNCTION_BASE, packed_bytes
from native_test_support import native_tools
from prepare_static_link import keep_colosseum_hsd
from rewrite_ios_ir import rewrite
from symbol_bindings import Scalar, Signature


class ColosseumStaticTests(unittest.TestCase):
    def test_boot_registry_requires_callbacks_with_fixed_abi(self):
        types = {'i': Scalar('i32'), 'p': Scalar('ptr'), 'v': Scalar('void')}
        entries = {
            address: (name, Signature(types[abi[0]], tuple(types[arg] for arg in abi[1:])))
            for address, (name, abi) in BOOT_CALLBACKS.items()
        }
        check_boot_callbacks(entries)
        for address in BOOT_CALLBACKS:
            with self.subTest(address=address):
                reduced = {key: entry for key, entry in entries.items() if key != address}
                with self.assertRaisesRegex(ValueError, f'{address:08x}'):
                    check_boot_callbacks(reduced)
        entries[0x801BFF18] = ('HSD_VIPreRetraceCB', Signature(Scalar('void'), (Scalar('ptr'),)))
        with self.assertRaisesRegex(ValueError, '801bff18'):
            check_boot_callbacks(entries)

    def test_retained_registry_uses_explicit_references_for_numeric_callbacks(self):
        entries = {**REQUIRED_ENTRIES, 0x80008000: ('discovered', 'v'), 0x80008004: ('outside_scope', 'v')}
        observed = {'discovered', 'colo_game_main'}
        retained, missing = retained_dol_registry(entries, observed)
        self.assertEqual(retained, {key: value for key, value in entries.items() if key != 0x80008004})
        self.assertEqual(missing, sorted(REQUIRED_ENTRIES.keys() - {0x800055E0}))
        self.assertNotIn(0x80008004, missing)

    def test_hsd_indirect_targets_follow_the_symbolic_table(self):
        label = f'lbl_{HSD_STATE_ADDRESS:08X}'
        callbacks = list(HSD_STATE_CALLBACKS.values())
        rows = [
            f'    (void*){1 << (index + 8):#x},\n    (void*)((u8*){name}),'
            for index, name in enumerate(callbacks)
        ]
        source = f'void* {label}[{2 * len(rows) + 2}] = {{\n' + '\n'.join(rows) + '\n    (void*)0x0,\n    (void*)0x0,\n};'
        symbols = {'data': {label: HSD_STATE_ADDRESS}, 'funcs': {name: address for address, name in HSD_STATE_CALLBACKS.items()}}
        check_state_table_source(source, symbols)
        for changed in (source.replace(callbacks[0], callbacks[1]), source.replace('(void*)0x100,', '(void*)0x200,'),
                        source.replace('(void*)0x0,\n};', '(void*)0x80000000,\n};')):
            with self.subTest(changed=changed), self.assertRaisesRegex(ValueError, '状態無効化テーブル'):
                check_state_table_source(changed, symbols)
        remapped = {**symbols, 'funcs': {**symbols['funcs'], callbacks[0]: 0x80003100}}
        with self.assertRaisesRegex(ValueError, '参照先'):
            check_state_table_source(source, remapped)

    def test_hsd_memory_verifies_before_copying_all_five_slots(self):
        table = '  %table = alloca %struct.__mem_cb, align 4\n'
        for index, (address, _, _) in enumerate(HSD_MEMORY_CALLBACKS):
            word = int.from_bytes(address.to_bytes(4, 'big'), 'little', signed=True)
            table += f'  %slot{index} = getelementptr inbounds %struct.__mem_cb, ptr %table, i32 0, i32 {index}\n'
            table += f'  store i32 {word}, ptr %slot{index}, align 4\n'
        register = '  call void @_HSD_MemSetCallbacks(ptr noundef %table, i32 noundef 20) #5\n'
        check_hsd_memory_registration(table + register)
        for changed in (table + register.replace('20', '16'), register + table,
                        table.replace('ptr %slot0,', 'ptr %slot1,') + register):
            with self.assertRaisesRegex(ValueError, 'HSDメモリー'):
                check_hsd_memory_registration(changed)
        setter = f'''  %base = load i64, ptr @orre_guest_base, align 8
  %address = add i64 %base, {HSD_MEMORY_TABLE}
  %record = inttoptr i64 %address to ptr
  call void @llvm.memcpy.p0.p0.i32(ptr align 4 %record, ptr align 4 %source, i32 20, i1 false)
'''
        check_hsd_memory_setter(setter)
        with self.assertRaisesRegex(ValueError, 'コピー先'):
            check_hsd_memory_setter(setter.replace(str(HSD_MEMORY_TABLE), str(HSD_MEMORY_TABLE + 4)))

    def test_hsd_memory_rejects_wrong_slot_endian_and_allocator_signature(self):
        path = f'''  %base = load i64, ptr @orre_guest_base, align 8
  %address = add i64 %base, {HSD_MEMORY_TABLE}
  %table = inttoptr i64 %address to ptr
  %slot = getelementptr inbounds %struct.__mem_cb, ptr %table, i32 0, i32 4
  %word = load i32, ptr %table, align 4
  %guest = call i32 @llvm.bswap.i32(i32 %word)
  %wide = zext i32 %guest to i64
  %logical = add i64 %wide, %base
  %isnull = icmp eq i32 %guest, 0
  %selected = select i1 %isnull, i64 0, i64 %logical
  %pointer = inttoptr i64 %selected to ptr
  %function = call ptr @colo_fn(ptr %pointer)
'''
        allocate = '  %result = call ptr %function(i32 noundef %size, i32 noundef 32, i32 noundef 0) #1\n'
        owns = '  %result = call i32 %function(ptr noundef %object) #1\n'
        check_hsd_memory_dispatch(path + allocate, 0)
        check_hsd_memory_dispatch(path.replace('load i32, ptr %table', 'load i32, ptr %slot') + owns, 4)
        for changed in (path.replace('load i32, ptr %table', 'load i32, ptr %slot') + allocate,
                        path.replace('@llvm.bswap.i32', '@unconverted') + allocate,
                        path + allocate.replace('call ptr', 'call i32'), path + allocate.replace('32,', '16,')):
            with self.assertRaisesRegex(ValueError, 'HSDメモリー'):
                check_hsd_memory_dispatch(changed, 0)

    def test_hsd_class_slots_validate_constant_and_swapped_callback_words(self):
        record = 0x80004000
        alloc, load = 0x80003100, 0x80003104
        encoded_alloc = int.from_bytes(alloc.to_bytes(4, 'big'), 'little')
        methods = {('_HSD_ClassInfo', 1): (alloc, 'allocate', 'pp'), ('HSD_CObjInfo', 1): (load, 'load', 'ipp')}
        body = f'''  %base = load i64, ptr @orre_guest_base, align 8
  %address = add i64 %base, {record}
  %class = inttoptr i64 %address to ptr
  %allocate = getelementptr inbounds %struct._HSD_ClassInfo, ptr %class, i32 0, i32 1
  %load = getelementptr inbounds %struct.HSD_CObjInfo, ptr %class, i32 0, i32 1
  %word = ptrtoint ptr inttoptr (i32 {load} to ptr) to i32
  %swapped = call i32 @llvm.bswap.i32(i32 %word)
  store i32 {encoded_alloc}, ptr %allocate, align 4
  store i32 %swapped, ptr %load, align 4
'''
        check_hsd_class_slots(body, record, methods)
        for changed in (body.replace(str(record), str(record + 4)), body.replace(str(encoded_alloc), str(alloc)),
                        body.replace('store i32 %swapped', 'store i32 %word'),
                        body.replace('ptr %load, align 4', 'ptr %allocate, align 4')):
            with self.assertRaisesRegex(ValueError, 'HSDクラス'):
                check_hsd_class_slots(changed, record, methods)

    def test_hsd_extra_class_initializer_cannot_take_the_dol_address(self):
        unit, name, address = HSD_CLASS_DUPLICATE
        functions = {name: address}
        pool = ExtraPool()
        pool.collect('hsd_class', f'define void @{name}() {{\n  ret void\n}}\n', functions.copy())
        scope_colosseum_class_initializer('hsd_class', functions)
        self.assertEqual(functions[name], address)
        scope_colosseum_class_initializer(unit, functions)
        word = ''.join(f'\\{byte:02X}' for byte in address.to_bytes(4, 'big'))
        record = f'@hsdClass = global <{{ [4 x i8] }}> <{{ [4 x i8] c"{word}" }}>, align 4'
        pool.collect(unit, f'{record}\ndefine void @{name}() {{\n  ret void\n}}\n', functions)
        pool.collect('effects', '''define void @callback() {
  ret void
}
define ptr @selection() {
  ret ptr @callback
}
''', {})
        pool.finalize()
        pool.prepare('effects')
        bind_colosseum_extra_class(pool)
        self.assertEqual(pool.address('hsd_class', name), address)
        self.assertEqual(pool.address('effects', 'callback'), FUNCTION_BASE)
        self.assertEqual(pool.address(unit, name), FUNCTION_BASE + 4)
        self.assertEqual(int.from_bytes(pool.blob, 'big'), FUNCTION_BASE + 4)
        with self.assertRaisesRegex(ValueError, '初期化欄が固定番地'):
            bind_colosseum_extra_class(pool)
        with self.assertRaisesRegex(ValueError, 'HSD追加クラス初期化'):
            scope_colosseum_class_initializer(unit, {name: address + 4})

    def test_hsd_dispatch_checks_the_callback_field_endianness_and_abi(self):
        source = f'''define void @HSD_StateInvalidate(i32 %mask) {{
entry:
  %base = load i64, ptr @orre_guest_base, align 8
  %table = add i64 %base, {HSD_STATE_ADDRESS}
  %ptr = inttoptr i64 %table to ptr
  %entry = getelementptr [0 x %struct.HSD_StateInvalidateEntry], ptr %ptr, i32 0, i32 %mask
  %callback = getelementptr inbounds %struct.HSD_StateInvalidateEntry, ptr %entry, i32 0, i32 1
  %word = load i32, ptr %callback, align 4
  %decoded = call i32 @llvm.bswap.i32(i32 %word)
  %logical = zext i32 %decoded to i64
  %host = add i64 %logical, %base
  %zero = icmp eq i32 %decoded, 0
  %selected = select i1 %zero, i64 0, i64 %host
  %arg = inttoptr i64 %selected to ptr
  %native = call ptr @colo_fn(ptr %arg)
  call void %native() #4
  ret void
}}
'''
        check_boot_registration_sites(HSD_STATE_UNIT, source)
        for changed in (source.replace('i32 0, i32 1', 'i32 0, i32 0'),
                        source.replace('@llvm.bswap.i32', '@identity'),
                        source.replace('call void %native()', 'call void %native(ptr %arg)')):
            with self.subTest(changed=changed), self.assertRaisesRegex(ValueError, '読込・呼出しABI'):
                check_boot_registration_sites(HSD_STATE_UNIT, changed)

    def test_boot_registration_reads_only_verified_guest_callbacks(self):
        callback = 0x800f8268
        source = f'''define void @GSinputInit() {{
entry:
  %basis = load i64, ptr @orre_guest_base, align 8
  %value = add i64 %basis, {callback}
  %input = inttoptr i64 %value to ptr
  %previous = call ptr @PADSetSamplingCallback(ptr noundef %input) #1
  ret void
}}
'''
        check_boot_registration_sites('game_input_input', source)
        for candidate in (source.replace(str(callback), str(callback + 4)),
                          source.replace('@orre_guest_base', '@host_base'),
                          source.replace('ptr noundef %input', 'ptr noundef null')):
            with self.assertRaisesRegex(ValueError, 'PADSetSamplingCallback'):
                check_boot_registration_sites('game_input_input', candidate)

    def test_gs_thread_exit_uses_the_saved_big_endian_word(self):
        source = f'''define void @GSthreadCreate(ptr %thread, ptr %context) {{
entry:
  %exit = getelementptr inbounds %struct.GSThreadCtx, ptr %context, i32 0, i32 2
  %word = call i32 @llvm.bswap.i32(i32 {GS_EXIT_ADDRESS})
  store i32 %word, ptr %exit, align 4
  ret void
}}
'''
        check_boot_registration_sites(GS_EXIT_UNIT, source)
        for text in (source.replace(str(GS_EXIT_ADDRESS), str(GS_EXIT_ADDRESS + 4)), source.replace('i32 0, i32 2', 'i32 0, i32 1')):
            with self.assertRaisesRegex(ValueError, '終了'):
                check_boot_registration_sites(GS_EXIT_UNIT, text)

    def test_gapp_uses_the_typed_dispatch_without_a_native_cast(self):
        source = '''define void @GSgappUpdate(i32 %id, ptr %task, ptr %arg) {
entry:
  %logic = call ptr @colo_fn(ptr %task)
  call void %logic(i32 noundef %id, ptr noundef %arg) #1
  ret void
}
'''
        source = ''.join(source.replace('@GSgappUpdate(', '@' + name + '(') for name in GAPP_LOOPS)
        result = bind_gapp_dispatch(source)
        self.assertEqual(result.count('call void @orre_gc6e01_gapp_dispatch('), len(GAPP_LOOPS))
        self.assertIn('@orre_gc6e01_gapp_dispatch(ptr %task, i32 noundef %id, ptr noundef %arg)', result)
        self.assertNotIn('@colo_fn(', result)
        with self.assertRaisesRegex(ValueError, '旧呼出し'):
            bind_gapp_dispatch(source.replace('ptr noundef %arg', 'i32 noundef %arg'))
        with self.assertRaisesRegex(ValueError, '変換後'):
            bind_gapp_dispatch(source.replace('  ret void', '  call void %logic() #1\n  ret void'))

    def test_gapp_retrace_stores_the_validated_word(self):
        source = '''define void @GSgappInit() {
entry:
  %base = load i64, ptr @orre_guest_base, align 8
  %value = add i64 %base, 2148527008
  %ptr = inttoptr i64 %value to ptr
  call void @fn_800D30A0(ptr noundef %ptr) #1
  ret void
}
declare dso_local void @fn_800D30A0(ptr noundef) #0
'''
        self.assertIn('call void @fn_800D30A0(i32 noundef 2148527008)', bind_gapp_retrace(source))
        with self.assertRaisesRegex(ValueError, 'ゲスト番地'):
            bind_gapp_retrace(source.replace('2148527008', '2148527012'))

    def test_floor_table_void_call_must_discard_the_old_result(self):
        source = '''define void @mainGameThread(ptr %table, i32 %count) {
entry:
  %old = call i32 @fn_800FF81C(ptr noundef %table, i32 noundef %count) #1
  ret void
}
declare dso_local i32 @fn_800FF81C(ptr noundef, i32 noundef) #0
'''
        self.assertIn('  call void @fn_800FF81C(ptr noundef %table, i32 noundef %count)', bind_floor_table(source))
        with self.assertRaisesRegex(ValueError, '戻り値'):
            bind_floor_table(source.replace('  ret void', '  call void @consume(i32 %old)\n  ret void'))

    def test_thread_abi_routes_the_void_scheduler_enable(self):
        source = '''declare dso_local void @OSEnableScheduler() #1
declare dso_local void @OSCreateThread(ptr, ptr, ptr, ptr, i32, i32, i32) #1
declare dso_local void @OSResumeThread(ptr) #1
declare dso_local void @fn_800A1E54(ptr, i32) #1
define void @fn_80006378(ptr %thread) {
  call void @OSEnableScheduler() #2
  call void @OSCreateThread(ptr null, ptr null, ptr null, ptr null, i32 8192, i32 1, i32 0) #2
  call void @OSResumeThread(ptr null) #2
  call void @fn_800A1E54(ptr %thread, i32 0) #2
  ret void
}
'''
        normalized = normalize_thread_abi('game_main_tail', source)
        self.assertEqual(normalized.count('@orre_gc6e01_OSEnableScheduler_void()'), 2)
        self.assertEqual(normalized.count('@orre_gc6e01_fn_800A1E54_discard('), 2)
        with self.assertRaisesRegex(ValueError, '終了待ちの出力先'):
            normalize_thread_abi('game_main_tail', source.replace('ptr %thread, i32 0', 'ptr %thread, i32 1'))
        for modified in (source.replace('call void @OSEnableScheduler()', 'call i32 @OSEnableScheduler()'),
                         source.replace('call void @OSEnableScheduler()', 'call void @OSEnableScheduler(i32 0)')):
            with self.subTest(modified=modified), self.assertRaisesRegex(ValueError, 'スレッドのABI'):
                normalize_thread_abi('game_main_tail', modified)

    def test_thread_abi_keeps_the_idle_clear_and_rejects_changed_calls(self):
        source = '''declare dso_local void @OSSetIdleFunction(i32 noundef, i32 noundef, i32 noundef, i32 noundef) #1
  call void @OSSetIdleFunction(i32 noundef 0, i32 noundef 0, i32 noundef 0, i32 noundef 0) #2
'''
        normalized = normalize_thread_abi('game_main', source)
        self.assertEqual(normalized.count('@orre_gc6e01_OSSetIdleFunction_clear('), 2)
        for modified in (source.replace('i32 noundef 0', 'i32 noundef 1', 1),
                         source.replace('i32 noundef 0', 'ptr noundef null', 1),
                         source + source.splitlines()[1] + '\n'):
            with self.subTest(modified=modified), self.assertRaisesRegex(ValueError, 'スレッド'):
                normalize_thread_abi('game_main', modified)

    def test_rel_stage_publishes_only_a_complete_relocated_copy(self):
        tests = Path(__file__).resolve().parent
        core = tests.parent / 'core'
        _, cc, _, flags, env, extension = native_tools()
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / ('colosseum-rel-stage-test' + extension)
            subprocess.run([str(cc), *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DORRE_RUNTIME_BUILD', '-I', str(core),
                            str(tests / 'colosseum_rel_stage_test.c'), str(core / 'colosseum_rel_layout.c'),
                            str(core / 'colosseum_rel_fingerprint.c'), str(core / 'colosseum_rel_stage.c'),
                            str(core / 'colosseum_rel_runtime.c'), str(core / 'function_dispatch.c'),
                            str(core / 'colosseum_rel_entry.c'), str(core / 'runtime_core.c'),
                            str(core / 'extra_image.c'), str(core / 'guest_window.c'), str(core / 'guest_access.c'),
                            '-o', str(executable)], check=True, env=env)
            subprocess.run([str(executable)], check=True, env=env)
            refused = subprocess.run([str(executable), 'require-unlinked-dependency'], env=env)
            self.assertEqual(refused.returncode, 42)

    def test_rel_resource_hooks_preserve_logical_size_and_unload_result(self):
        source = '''define dso_local ptr @fn_8017F484(i32 noundef %group, i32 noundef %handle, i32 noundef %size) #0 {
  %call15 = call i32 @OSLink(ptr noundef %info14, ptr noundef %31) #2
  %call26 = call i32 @OSLink(ptr noundef %info25, ptr noundef %55) #2
  %call29 = call i32 @OSLink(ptr noundef %info28, ptr noundef %57) #2
  ret ptr null
}
define dso_local i32 @fn_8017F6B4(ptr noundef %unused, i32 noundef %group, i32 noundef %handle) #0 {
  %resource = call ptr @GSresGetResource(i32 noundef %group, i32 noundef %handle) #2
  %epilog = call ptr @colo_fn(ptr %resource)
  call void %epilog()
  %unlinked = call i32 @fn_8009EFE4(ptr noundef %resource) #2
  ret i32 1
}
declare dso_local i32 @OSLink(ptr noundef, ptr noundef) #1
declare dso_local i32 @fn_8009EFE4(ptr noundef) #1
'''
        result = adapt_rel_resources(source)
        self.assertEqual(result.count('call void @orre_gc6e01_rel_require_resource('), 3)
        self.assertEqual(result.count('i32 %size, i32 %group, i32 %handle)'), 3)
        self.assertNotIn('call ptr @colo_fn(', result)
        self.assertIn('ret i32 %orre.released', result)
        with self.assertRaisesRegex(ValueError, '未使用の戻り値'):
            adapt_rel_resources(source.replace('  ret ptr null', '  %used = add i32 %call15, 1\n  ret ptr null'))

    def test_projection_legacy_declarations_follow_verified_calls(self):
        source = '''declare dso_local void @C_MTXPerspective() #1
declare dso_local void @C_MTXOrtho() #1
define void @project(ptr %matrix) {
  call void @C_MTXPerspective(ptr %matrix, float 1.0, float 2.0, float 3.0, float 4.0) #2
  call void @C_MTXOrtho(ptr %matrix, float 1.0, float 2.0, float 3.0, float 4.0, float 5.0, float 6.0) #2
  ret void
}
'''
        result = normalize_projection_abi(PROJECTION_UNIT, source)
        self.assertIn('declare dso_local void @C_MTXPerspective(ptr, float, float, float, float)', result)
        self.assertIn('declare dso_local void @C_MTXOrtho(ptr, float, float, float, float, float, float)', result)
        self.assertEqual(normalize_projection_abi('other', source), source)
        with self.assertRaisesRegex(ValueError, '呼び出しABI'):
            normalize_projection_abi(PROJECTION_UNIT, source.replace('float 6.0', 'double 6.0'))
        with self.assertRaisesRegex(ValueError, '旧宣言'):
            normalize_projection_abi(PROJECTION_UNIT, source.replace('C_MTXOrtho()', 'C_MTXOrtho(ptr)'))

    def test_rel_relocations_stay_in_the_declared_streams_and_sections(self):
        tests = Path(__file__).resolve().parent
        core = tests.parent / 'core'
        _, cc, _, flags, env, extension = native_tools()
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / ('colosseum-rel-relocations-test' + extension)
            subprocess.run([str(cc), *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', str(core),
                            str(tests / 'colosseum_rel_relocations_test.c'), str(core / 'colosseum_rel_layout.c'),
                            '-o', str(executable)], check=True, env=env)
            subprocess.run([str(executable)], check=True, env=env)

    def test_rel_layout_generated_table_is_checked_without_mutation(self):
        layout = {'id': 7, 'base': 0x81c03000, 'size': 0xa0, 'bss': 0x81c030c0, 'bss_size': 0x20,
                  'sections': [[0, 0], [0x6d, 0x10], [0x7c, 0x10], [0, 0x20]],
                  'entry_addresses': [0x81c03078, 0x81c0306c, 0x81c03070],
                  'disc_sha1': 'fc718d953276e6fdb42eaaea359a9cc7743a63cb'}
        tests = Path(__file__).resolve().parent
        core = tests.parent / 'core'
        _, cc, _, flags, env, extension = native_tools()
        with tempfile.TemporaryDirectory() as directory:
            table = Path(directory) / 'layout.c'
            table.write_text(rel_layout_source([layout]), encoding='utf-8')
            executable = Path(directory) / ('colosseum-rel-layout-test' + extension)
            subprocess.run([str(cc), *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', str(core),
                            str(tests / 'colosseum_rel_layout_test.c'), str(core / 'colosseum_rel_layout.c'),
                            str(table), '-o', str(executable)], check=True, env=env)
            subprocess.run([str(executable)], check=True, env=env)

    def test_private_byte_array(self):
        source = r'@s = private unnamed_addr constant [4 x i8] c"ab\\\00", align 1'
        self.assertEqual(packed_bytes(source), (b'ab\\\0', 1))
        with self.assertRaises(ValueError):
            packed_bytes(source.replace('[4 x i8]', '[3 x i8]'))

    def test_rel_address_needs_its_placement(self):
        source = '''@data = external global i8
define i8 @f() {
entry:
  %value = load i8, ptr @data
  ret i8 %value
}
'''
        address = 0x81C00100
        with self.assertRaises(ValueError):
            rewrite(source, {'data': address})
        with self.assertRaises(ValueError):
            rewrite(source, {'data': address}, rel_ranges=((address + 4, address + 64),))
        result = rewrite(source, {'data': address}, rel_ranges=((address, address + 4),))
        self.assertIn('@orre_guest_base', result)

    def test_only_matching_alias_and_call_type_bind(self):
        source = '''declare i32 @correct__c1(ptr)
declare i32 @mismatched__c2(i32)
declare i32 @wrongcall__c3(ptr)
define i32 @correct(ptr %arg) {
  ret i32 1
}
define i32 @mismatched(ptr %arg) {
  ret i32 2
}
define i32 @wrongcall(ptr %arg) {
  ret i32 3
}
define i32 @use(ptr %arg) {
  %correct = call i32 @correct__c1(ptr %arg)
  %wrong = call i32 @wrongcall__c3(i32 1)
  ret i32 %correct
}
'''
        cases = {'correct__c1': 'correct', 'mismatched__c2': 'mismatched', 'wrongcall__c3': 'wrongcall',
                 'unavailable__c4': 'unavailable'}
        selected, pending = bindings(cases, [source])
        self.assertEqual(set(selected), {'correct__c1'})
        self.assertEqual(pending, {'mismatched__c2': 'unequal_abi', 'wrongcall__c3': 'unsupported_reference',
                                   'unavailable__c4': 'missing_provider'})

    def test_toolentry_alloc_checks_both_fixed_calls_and_the_handle_abi(self):
        provider, alias = '_toolentryAlloc__FUl', '_Z15_toolentryAllocm'
        source = f'''declare zeroext i16 @{alias}(i32)
define zeroext i16 @{provider}(i32 %size) {{
  ret i16 7
}}
define zeroext i16 @allocate(i32 %size) {{
  %first = call zeroext i16 @{alias}(i32 %size)
  %second = call zeroext i16 @{alias}(i32 64)
  ret i16 %second
}}
'''
        cases = {alias: provider}
        selected, pending = bindings(cases, [source])
        self.assertEqual(selected[alias][0], provider)
        self.assertEqual(pending, {})
        for changed in (source.replace('zeroext i16', 'i32').replace('ret i16', 'ret i32'),
                        source.replace(f'  %first = call zeroext i16 @{alias}(i32 %size)\n', ''),
                        source.replace(f'@{alias}(i32 64)', f'@{alias}(i64 64)')):
            selected, pending = bindings(cases, [changed])
            self.assertEqual(selected, {})
            self.assertIn(alias, pending)

    def test_hsd_keeps_retail_prototypes(self):
        original = '''define void @fn_80193AF0(ptr %mem, i32 %size) {
  ret void
}
define ptr @fn_80193B10(i32 %size) {
  ret ptr null
}
'''
        extra = '''define void @fn_80193AF0(ptr %cls) {
  ret void
}
define void @fn_80193B10(ptr %info) {
  ret void
}
'''
        use = '''declare ptr @fn_80193B10(i32)
define ptr @use() {
  %mem = call ptr @fn_80193B10(i32 12)
  ret ptr %mem
}
'''
        sources = {'hsd_class': original, 'port_hsd_class_extra': extra, 'test': use}
        symbols = {'fn_80193AF0': 0x80193AF0, 'fn_80193B10': 0x80193B10}
        result = keep_colosseum_hsd(sources, symbols, '')
        self.assertEqual(result['hsd_class'], original)
        self.assertEqual(result['test'], use)
        self.assertFalse(result['port_hsd_class_extra'].strip())
        with self.assertRaisesRegex(ValueError, '追加定義が参照'):
            keep_colosseum_hsd({**sources, 'port_hsd_class_extra': extra + '@fn = global ptr @fn_80193B10\n'},
                               symbols, '')
        with self.assertRaisesRegex(ValueError, '呼び出しまたは参照'):
            keep_colosseum_hsd({**sources, 'test': use.replace('i32 12', 'ptr null')}, symbols, '')

    def test_early_clear_keeps_other_libc_calls(self):
        source = '''declare ptr @memset(ptr, i32, i32)
define i32 @colo_game_main() {
  %result = call ptr @memset(ptr noundef %block, i32 noundef 0, i32 noundef 6144) #1
  ret i32 0
}
define ptr @other() {
  %result = call ptr @memset(ptr noundef %block, i32 noundef 0, i32 noundef 16) #1
  ret ptr %result
}
'''
        result = bind_early_clear(source)
        self.assertIn('call ptr @orre_gc6e01_clear_startup_block(ptr noundef %block', result)
        self.assertIn('call ptr @memset(ptr noundef %block, i32 noundef 0, i32 noundef 16)', result)
        with self.assertRaisesRegex(ValueError, '低メモリーを初期化'):
            bind_early_clear(source.replace('6144', '6145'))

    def test_only_confirmed_units_adapt_interrupt_returns(self):
        source = 'declare void @OSRestoreInterrupts(i32)\n  call void @OSRestoreInterrupts(i32 1)\n'
        exports = {RESTORE: Signature(Scalar('i32'), (Scalar('i32'),))}
        units = [(unit, source) for unit in sorted(VOID_UNITS)]
        rewritten, imported = check_imports(units, exports)
        self.assertEqual(rewritten.keys(), VOID_UNITS)
        self.assertEqual(imported, [RESTORE_VOID])
        self.assertTrue(all('@' + RESTORE_VOID + '(' in text for text in rewritten.values()))
        with self.assertRaisesRegex(ValueError, 'ABIが一致しません'):
            check_imports([*units, ('other', source)], exports)

    def test_gxvi_abi_inventory_keeps_mixed_and_untyped_uses(self):
        use = '''declare void @GXSetAlphaUpdate(i8 zeroext)
declare void @GXSetAlphaUpdateExtra(i16 zeroext)
declare void @VISetBlack(i32)
@callback = global ptr @VISetBlack
define void @entry() {
  call void @GXSetAlphaUpdate(i32 1)
  call void @VISetBlack(i32 1)
  ret void
}
'''
        observed = collect_imports({'GXSetAlphaUpdate', 'VISetBlack'}, [('fixture', use)])
        self.assertEqual(observed['GXSetAlphaUpdate'], {'void(i8 zeroext)': {'fixture'}, 'void(i32)': {'fixture'}})
        self.assertEqual(observed['VISetBlack'], {'void(i32)': {'fixture'}, 'unsupported': {'fixture'}})

    def test_pad_recalibrate_preserves_discarded_result(self):
        source = '''declare dso_local void @PADRecalibrate(i32 noundef) #1
define void @release_pad() {
  call void @PADRecalibrate(i32 noundef -268435456) #2
  ret void
}
'''
        updated = normalize_input_abi('game_main', source)
        self.assertIn('declare dso_local i32 @PADRecalibrate', updated)
        self.assertIn('%orre.pad.recalibrate.status = call i32 @PADRecalibrate', updated)

    def test_sampling_rate_changes_only_an_unused_result(self):
        source = '''declare dso_local i32 @SISetSamplingRate(i32 noundef) #1
define i32 @init_pad() {
  %value = call i32 @SISetSamplingRate(i32 noundef 11) #2
  ret i32 0
}
'''
        updated = normalize_input_abi('game_input_input', source)
        self.assertIn('declare dso_local void @SISetSamplingRate', updated)
        self.assertIn('call void @SISetSamplingRate(i32 noundef 11)', updated)
        self.assertNotIn('%value', updated)
        with self.assertRaisesRegex(ValueError, '返値が未使用'):
            normalize_input_abi('game_input_input', source.replace('ret i32 0', 'ret i32 %value'))

    def test_pad_reset_keeps_the_channel_mask_in_gsinputread(self):
        source = '''declare dso_local void @fn_800AAD34(i32 noundef) #1
define i32 @GSinputRead(i32 %mask) {
  call void @fn_800AAD34(i32 noundef %mask) #2
  ret i32 0
}
'''
        updated = normalize_pad_reset(source)
        self.assertIn('declare dso_local i32 @PADReset(i32 noundef)', updated)
        self.assertIn('call i32 @PADReset(i32 noundef %mask)', updated)
        with self.assertRaisesRegex(ValueError, 'PADReset'):
            normalize_pad_reset(source.replace('GSinputRead', 'another_input'))

    def test_si_probe_uses_the_fixed_argument_type(self):
        unit = 'game_menu_menu_candidate_r47_80079C1C'
        source = '''declare dso_local i32 @SIProbe(...) #1
define i32 @probe_twice() {
  %first = call i32 (i32) @SIProbe(i32 noundef 1) #2
  %second = call i32 (i32) @SIProbe(i32 noundef 1) #2
  ret i32 %second
}
'''
        updated = normalize_input_abi(unit, source)
        self.assertIn('declare dso_local i32 @SIProbe(i32)', updated)
        self.assertEqual(updated.count('call i32 @SIProbe(i32 noundef 1)'), 2)
        with self.assertRaisesRegex(ValueError, '宣言が一致しません'):
            normalize_input_abi(unit, source.replace('%first = call i32 (i32)', '%first = call i32 (i64)'))

    def test_gx_state_selects_only_verified_argument_widths(self):
        source = '''declare void @GXSetAlphaUpdate(i32)
declare void @GXSetCoPlanar(i8 zeroext)
declare void @GXSetProjection(ptr, i32)
define void @setup(ptr %matrix) {
  call void @GXSetAlphaUpdate(i32 1)
  call void @GXSetCoPlanar(i8 zeroext 0)
  call void @GXSetProjection(ptr %matrix, i32 1)
  ret void
}
'''
        updated, names, adapters = adapt_imports('fixture', source)
        self.assertEqual(names, {'GXSetAlphaUpdate': 'orre_gc6e01_gx_state_GXSetAlphaUpdate_legacy',
                                 'GXSetCoPlanar': 'orre_gc6e01_gx_state_GXSetCoPlanar'})
        self.assertEqual(adapters, {'GXSetAlphaUpdate'})
        self.assertIn('call void @GXSetProjection(ptr %matrix, i32 1)', updated)
        with self.assertRaisesRegex(ValueError, '単位内の型が混在'):
            adapt_imports('fixture', source.replace('GXSetAlphaUpdate(i32 1)', 'GXSetAlphaUpdate(i8 zeroext 1)'))
        with self.assertRaisesRegex(ValueError, 'ABIが一致しません'):
            adapt_imports('fixture', source.replace('GXSetAlphaUpdate(i32 1)', 'GXSetAlphaUpdate(ptr null)'))
        with self.assertRaisesRegex(ValueError, '参照形式が一致しません'):
            adapt_imports('fixture', source + '@callback = global ptr @GXSetAlphaUpdate\n')
