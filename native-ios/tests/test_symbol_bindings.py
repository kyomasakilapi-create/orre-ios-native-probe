"""型付き接続と資源ポインターの引数復元を、自作コードだけで実行検証する。"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from symbol_bindings import (Scalar, Signature, binding_ir, isolate_camera_entries, normalize_matrix_abi,
                             normalize_ppc_sync, parse_signature, restore_unload_arguments, retain_functions, word_signature)
from native_test_support import native_tools
from build_ios_runtime import check_provider_abi
from build_symbol_bindings import guard_discarded_resource_flush, rewrite_hologram_fifo
from xd_registry_audit import generated_wrappers, registry_coverage, require_retail_coverage, retail_code, verified_entry


class BindingTests(unittest.TestCase):
    def test_word_signatures_encode_narrow_native_integer_types(self):
        cases = (('declare signext i16 @f(i1, i8 zeroext, i8 signext, i16 zeroext, i32, ptr)', 'SbcCsip'),
                 ('declare zeroext i1 @f()', 'b'), ('declare void @f()', 'v'),
                 ('declare i8 @f()', None), ('declare void @f(i16)', None),
                 ('declare i32 @f(float)', None), ('declare i64 @f()', None))
        for header, expected in cases:
            with self.subTest(header=header):
                self.assertEqual(word_signature(parse_signature(header)[1]), expected)

    def test_registry_reconciles_only_verified_names_and_addresses(self):
        entry, target, ambiguous = 0x80003100, 0x80003104, 0x80003108
        code = retail_code('''main = .init:0x80003100; // type:function size:0x4
retail = .text:0x80003104; // type:function size:0x4
shared = .text:0x80003108; // type:function size:0x4
plain_data = .text:0x8000310C; // type:object size:0x4
''')
        main = 'define void @main(i32 %argc, ptr %argv) {\n  ret void\n}\n'
        self.assertEqual(verified_entry(main, parse_signature(main)[1], entry, code), (entry, 'colo_game_main'))
        with self.assertRaises(ValueError):
            verified_entry(main, parse_signature(main)[1], target, code)
        bindings = [{'元の名前': 'retail', '新しい名前': 'native'},
                    {'元の名前': 'shared', '新しい名前': 'native'},
                    {'元の名前': 'plain_data', '新しい名前': 'native'}]
        wrapper = 'define i32 @native() {\n  ret i32 42\n}\n'
        result = generated_wrappers(bindings, [wrapper], {'retail': target, 'shared': ambiguous, 'plain_data': target + 8},
                                    code, {ambiguous: {'different_abi', 'another_native'}})
        self.assertEqual(result, {target: ('native', parse_signature(wrapper)[1])})

    def test_registry_distinguishes_unknown_code_and_executable_abi(self):
        code = {0x80003100: {'callback'}, 0x80003104: {'unsupported'}, 0x80003108: {'ambiguous'}, 0x8000310c: {'missing'}}
        selected = {0x80003100: ('callback', Signature(Scalar('void'), ())), 0x80003104: ('unsupported', None)}
        ir = '''define void @synthetic(ptr %dynamic) {
  %base = load i64, ptr @orre_guest_base, align 8
  %address = add i64 %base, 2147496192
  %known = inttoptr i64 %address to ptr
  call void @PortGSthread_Create(ptr null, ptr %known, ptr null, i32 0)
  call void @PortGSthread_Create(ptr null, ptr %dynamic, ptr inttoptr (i32 -2147471096 to ptr), i32 0)
  ret void
}
'''
        with tempfile.TemporaryDirectory() as folder:
            config = Path(folder) / 'GXXE01'
            config.mkdir()
            (config / 'build.sha1').write_text('hash build/GXXE01/main.dol\n', encoding='utf-8')
            report = registry_coverage(config, {'unit': 'game/synthetic.c'}, {'unit': ir}, code, selected, {0x80003108}, {},
                                       {'証明済み': [(address, 'unit', 'symbol') for address in code]})
        self.assertEqual(report['DOL']['提供元未確認の番地'], [0x8000310c])
        self.assertEqual(report['REL']['AOT単位数'], 0)
        self.assertEqual(report['GSスレッド登録']['内訳'], {'ワードABIあり': 1, '終了関数なし': 1,
                                                         '実行時の値': 1, '曖昧なネイティブ提供元': 1})
        self.assertEqual(report['関数ポインター参照']['証明済み']['内訳'], {'ワードABIあり': 1, 'ワードABIなし': 1,
                                                                           '曖昧なネイティブ提供元': 1, '登録なし': 1})
        with self.assertRaisesRegex(ValueError, '関数ポインター'):
            require_retail_coverage(report)
        report['関数ポインター参照'].clear()
        with self.assertRaisesRegex(ValueError, 'GSスレッド'):
            require_retail_coverage(report)
        report['GSスレッド登録']['呼出し'].pop()
        require_retail_coverage(report)

    def test_discarded_resource_has_no_range_to_flush(self):
        name = 'colo.game_pxdvs_GSAPI_GSfsys_GSfsys2._ZL29_fsysBackgroundTaskNormalTypeP6FsysBGh'
        ir = f'''declare void @DCFlushRange(ptr, i32)
define void @{name}(ptr %destination, i32 %length, ptr %done) {{
  call void @DCFlushRange(ptr noundef %destination, i32 noundef %length)
  store i8 1, ptr %done
  ret void
}}
define void @other_resource(ptr %destination, i32 %length) {{
  call void @DCFlushRange(ptr noundef %destination, i32 noundef %length)
  ret void
}}
'''
        text = guard_discarded_resource_flush(ir)
        self.assertEqual(text.split('define void @other_resource')[1], ir.split('define void @other_resource')[1])
        with self.assertRaises(ValueError):
            guard_discarded_resource_flush(ir.replace('call void @DCFlushRange', 'call void @unexpected'))

        main = '''#include <stddef.h>
unsigned flushes;
void *seen;
unsigned size;
void DCFlushRange(void *pointer, unsigned length) {
    if (!length) return;
    ++flushes;
    seen = pointer;
    size = length;
}
void finish(void *, unsigned, unsigned char *);
int main(void) {
    unsigned char destination[64];
    unsigned char done = 0;
    finish(NULL, sizeof destination, &done);
    if (done != 1 || flushes != 0) return 1;
    done = 0;
    finish(destination, sizeof destination, &done);
    if (done != 1 || flushes != 1 || seen != destination || size != sizeof destination) return 2;
    return 0;
}
'''
        clang, cc, flags, host_flags, env, suffix = native_tools()
        with tempfile.TemporaryDirectory(prefix='orre-resource-flush-') as directory:
            folder = Path(directory)
            llvm, source, obj, executable = (folder / item for item in ('task.ll', 'main.c', 'task.o', 'check' + suffix))
            llvm.write_text(text.replace(f'@{name}(', '@finish('), encoding='utf-8')
            source.write_text(main, encoding='utf-8')
            for command in ([clang, '--no-default-config', *flags, '-O2', '-c', llvm, '-o', obj],
                            [cc, *host_flags, source, obj, '-o', executable], [executable]):
                result = subprocess.run(list(map(str, command)), env=env, capture_output=True, text=True, timeout=60)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_hologram_writes_two_zero_halfwords(self):
        ir = """define void @synthetic() {
  call void @colo_wgpipe_i16(i16 0)
  %loaded = call i16 @colo_mmio_read16(i32 -872382464)
  %coord = or i16 %loaded, 0
  call void @colo_wgpipe_i16(i16 %coord)
  ret void
}
"""
        text = rewrite_hologram_fifo(ir)
        self.assertEqual(text.count('call void @colo_wgpipe_i16(i16 0)'), 2)
        self.assertNotIn('@colo_mmio_read16', text)
        with self.assertRaises(ValueError):
            rewrite_hologram_fifo(ir.replace('ret void', 'call void @other(i16 %coord)\n  ret void'))
        with self.assertRaises(ValueError):
            rewrite_hologram_fifo(ir.replace('-872382464', '-872402924'))

    def test_argument_extension_attributes(self):
        _, sig = parse_signature('declare zeroext i8 @example(i16 noundef zeroext, ptr noundef) #2')
        self.assertEqual(sig.declaration('target'), 'declare zeroext i8 @target(i16 zeroext, ptr)')

    def test_argument_count_and_pointer_conversion_are_rejected(self):
        for a, b in [(Signature(Scalar('void'), ()), Signature(Scalar('void'), (Scalar('ptr'),))),
                     (Signature(Scalar('ptr'), (Scalar('ptr'),)), Signature(Scalar('i32'), (Scalar('ptr'),)))]:
            with self.subTest(source=a), self.assertRaises(ValueError): binding_ir('a', a, 'b', b, True)

    def test_unknown_signedness_is_rejected(self):
        with self.assertRaisesRegex(ValueError, '符号'):
            binding_ir('a', Signature(Scalar('i32'), ()), 'b', Signature(Scalar('i8'), ()), True)

    def test_varargs_and_byval_are_rejected(self):
        for line in ['declare void @a(i32, ...)', 'declare void @a(ptr byval(i32))']:
            with self.subTest(line=line), self.assertRaises(ValueError): parse_signature(line)

    def test_missing_resource_callback_is_rejected(self):
        with self.assertRaisesRegex(ValueError, '不足'): restore_unload_arguments('', {'missing': 'old'})

    def test_missing_retained_definition_is_rejected(self):
        with self.assertRaisesRegex(ValueError, '保持対象'): retain_functions('', ['missing'])

    def test_unused_inverse_result_keeps_unnamed_value_numbers(self):
        source = '''declare void @PSMTXInverse(ptr, ptr)
define i32 @synthetic(ptr %0) {
  call void @PSMTXInverse(ptr %0, ptr %0)
  %2 = add i32 1, 2
  ret i32 %2
}
'''
        result = normalize_matrix_abi(source)
        self.assertIn('declare i32 @PSMTXInverse(ptr, ptr)', result)
        self.assertIn('%orre.matrix.discard.1 = call i32 @PSMTXInverse(ptr %0, ptr %0)', result)
        self.assertIn('%2 = add i32 1, 2', result)
        self.assertEqual(normalize_matrix_abi(result), result)

    def test_rotation_uses_the_adapter_only_for_a_wide_axis(self):
        self.assertEqual(normalize_matrix_abi('declare void @PSMTXRotRad(ptr, i32, float)'),
                         'declare void @orre_xd_PSMTXRotRad_i32(ptr, i32, float)')
        narrow = 'declare void @PSMTXRotRad(ptr, i8 signext, float)'
        self.assertEqual(normalize_matrix_abi(narrow), narrow)
        with self.assertRaisesRegex(ValueError, '回転軸'):
            normalize_matrix_abi(narrow.replace('signext', 'zeroext'))

    def test_camera_calls_keep_the_public_name(self):
        source = ("define void @GScameraLoadProjection(ptr %camera, ptr %layer) {\n  ret void\n}\n"
                  "define void @synthetic(ptr %camera) {\n  call void @GScameraLoadProjection(ptr %camera, ptr null)\n  ret void\n}\n")
        text, entries = isolate_camera_entries(source)
        self.assertEqual(set(entries), {'GScameraLoadProjection'})
        self.assertIn('define void @orre_xd_original_GScameraLoadProjection(', text)
        self.assertIn('call void @GScameraLoadProjection(ptr %camera, ptr null)', text)
        self.assertIn('declare void @GScameraLoadProjection(ptr, ptr)', text)

    def test_ppc_sync_requires_an_empty_argument_list(self):
        text = 'declare dso_local void @PPCSync(...)\n  call void () @PPCSync()'
        self.assertEqual(normalize_ppc_sync(text), 'declare dso_local void @PPCSync()\n  call void @PPCSync()')
        with self.assertRaisesRegex(ValueError, 'PPCSync'):
            normalize_ppc_sync('  call void @PPCSync(i32 1)')

    def test_provider_bridge_must_match_narrow_integer_arguments(self):
        definition = 'define void @orre_rules_narrow(i32 %a, i16 zeroext %b, i8 zeroext %c) { ret void }'
        correct = 'declare void @orre_rules_narrow(i32, i16 zeroext, i8 zeroext)'
        check_provider_abi((definition, correct))
        with self.assertRaisesRegex(ValueError, 'orre_rules_narrow'):
            check_provider_abi((definition, 'declare void @orre_rules_narrow(i32, i32, i32)'))

    def test_typed_calls_and_resource_pointer_execute(self):
        clang, cc, flags, host_flags, env, suffix = native_tools()
        def run(command):
            r = subprocess.run(list(map(str, command)), env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=60)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

        target = '''void *seen;
_Bool native_bool(int x){return x!=0;}
signed char native_signed(void){return -7;}
unsigned char native_byte(void){return 250;}
int native_low(void){return 0x1234;}
int native_flag(_Bool x){return x?91:8;}
double native_float(double x,float y){return x+y;}
void native_release(void *p){seen=p;}
'''
        main = '''extern void *seen;
unsigned char old_bool(int); int old_signed(void); unsigned old_byte(void);
unsigned char old_low(void); int old_flag(unsigned char); double old_float(double,float);
int cb(void*,unsigned,unsigned);
int retained(int);
int main(void){int resource=42;
 if(old_bool(-3)!=1 || old_bool(0)!=0 || old_signed()!=-7 || old_byte()!=250) return 1;
 if(old_low()!=0x34 || old_flag(2)!=91 || old_flag(0)!=8 || old_float(1.25,2.5f)!=3.75) return 2;
 if(cb(&resource,3,4)!=1 || seen!=&resource || retained(7)!=12) return 3;
 return 0;}
'''
        callback = 'void bad_release(void); int cb(void *p,unsigned a,unsigned b){bad_release();return 1;}'
        with tempfile.TemporaryDirectory(prefix='orre-bindings-') as directory:
            folder = Path(directory); texts = {}
            for name, text in [('target', target), ('main', main), ('callback', callback)]:
                c = folder / (name + '.c'); ll = folder / (name + '.ll')
                c.write_text(text, encoding='utf-8')
                run([clang, '--no-default-config', *flags, '-fno-discard-value-names', '-O0', '-S', '-emit-llvm', c, '-o', ll])
                texts[name] = ll.read_text(encoding='utf-8')
            # Windows C ABIで省略される小整数の拡張属性を、自作calleeの契約として明記する。
            for name, extension in [('native_signed', 'signext'), ('native_byte', 'zeroext')]:
                line = next(line for line in texts['target'].splitlines() if line.startswith('define ') and '@' + name + '(' in line)
                if not parse_signature(line)[1].result.extension:
                    texts['target'] = texts['target'].replace(line, line.replace('i8 @' + name, extension + ' i8 @' + name))
            texts['callback'] = restore_unload_arguments(texts['callback'], {'cb': 'bad_release'})
            signatures = {}
            for text in texts.values():
                for line in text.splitlines():
                    if line.startswith(('define ', 'declare ')):
                        try: name, sig = parse_signature(line); signatures[name] = sig
                        except ValueError: pass
            wrappers = []; declarations = []
            for stem in ['bool', 'signed', 'byte', 'low', 'flag', 'float', 'release']:
                a = 'old_' + stem if stem != 'release' else 'bad_release'; b = 'native_' + stem
                wrappers.append(binding_ir(a, signatures[a], b, signatures[b], True))
                declarations.append(signatures[b].declaration(b))
            texts['bindings'] = '\n'.join(declarations + wrappers)
            texts['retained'] = retain_functions('define linkonce_odr i32 @retained(i32 %x) {\nentry:\n %v = add i32 %x, 5\n ret i32 %v\n}\n', ['retained'])
            objects = []
            for name, text in texts.items():
                ll = folder / (name + '.ll'); obj = folder / (name + '.o')
                ll.write_text(text, encoding='utf-8')
                run([clang, '--no-default-config', *flags, '-O2', '-c', ll, '-o', obj]); objects.append(obj)
            executable = folder / ('check' + suffix)
            run([cc, *host_flags, *objects, '-o', executable]); run([executable])


if __name__ == '__main__': unittest.main(verbosity=2)
