"""重複解決の拒否条件と、別単位からの呼出先が同じ提供元へ揃うことを検証する。"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from function_providers import resolve


def function(value, linkage=''):
    return f'define {linkage}i32 @shared(i32 %x) {{\nentry:\n  %v = add i32 %x, {value}\n  ret i32 %v\n}}\n'


class ProviderTests(unittest.TestCase):
    def test_unknown_duplicate_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'リスト外'):
            resolve([('a', function(1)), ('b', function(2))], {})

    def test_reordered_or_missing_definitions_are_rejected(self):
        for units in [[('b', function(2)), ('a', function(1))], [('a', function(1))]]:
            with self.subTest(units=units), self.assertRaises(ValueError):
                resolve(units, {'shared': ('a', 2)})

    def test_mismatched_signature_is_rejected(self):
        with self.assertRaisesRegex(ValueError, '呼出規約・型'):
            resolve([('a', function(1)), ('b', function(2).replace('i32', 'i64'))], {'shared': ('a', 2)})

    def test_first_strong_definition_wins_over_weak(self):
        units = [('weak', function(999, 'weak_odr ')), ('a', function(1)), ('b', function(2))]
        output, policy = resolve(units, {'shared': ('a', 2)})
        self.assertEqual(output['weak'], units[0][1])
        self.assertEqual(output['a'], units[1][1])
        self.assertEqual(output['b'], 'declare i32 @shared(i32 %x)\n')
        self.assertEqual(policy[0]['選択した単位'], 'a')

    def test_duplicate_unit_name_is_rejected(self):
        with self.assertRaisesRegex(ValueError, '単位名'):
            resolve([('a', function(1)), ('a', function(2))], {'shared': ('a', 2)})

    def test_cross_unit_calls_use_explicit_provider(self):
        root = Path(__file__).resolve().parents[2]
        env = dict(os.environ)
        if sys.platform == 'win32':
            # 取得済みMinGWリンカーの非ASCIIパス制限を、同じ作業場所の既存エイリアスで回避する。
            if Path('O:/').exists() and Path('O:/').resolve() == root: root = Path('O:/')
            mingw = root / 'tools/windows/msys64/mingw64'
            clang = root / 'tools/windows/msys64/llvm-mingw/bin/clang-19.exe'
            cc = mingw / 'bin/gcc.exe'; flags = ['--target=x86_64-w64-windows-gnu']
            env['PATH'] = str(mingw / 'bin') + os.pathsep + env.get('PATH', '')
            env['GCC_EXEC_PREFIX'] = mingw.as_posix() + '/lib/gcc/'
            env['COMPILER_PATH'] = str(mingw / 'bin')
            env['LIBRARY_PATH'] = str(mingw / 'lib') + os.pathsep + str(mingw / 'lib/gcc/x86_64-w64-mingw32/16.2.0')
            host_flags = []; suffix = '.exe'
        else:
            clang = cc = subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip()
            sdk = subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip()
            flags = host_flags = ['-isysroot', sdk, '-mmacosx-version-min=11.0']; suffix = ''

        def run(command):
            result = subprocess.run(list(map(str, command)), env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

        with tempfile.TemporaryDirectory(prefix='orre-provider-') as directory:
            folder = Path(directory); units = []
            for name, add, caller in [('a', 7, 'first'), ('b', 101, 'second')]:
                source = folder / (name + '.c'); ir = folder / (name + '.ll')
                source.write_text(f'int shared(int x){{return x+{add};}} int {caller}(int x){{return shared(x);}}', encoding='utf-8')
                run([clang, '--no-default-config', *flags, '-O0', '-S', '-emit-llvm', source, '-o', ir])
                units.append((name, ir.read_text(encoding='utf-8')))
            texts, _ = resolve(units, {'shared': ('a', 2)})
            objects = []
            for name, text in texts.items():
                ir = folder / (name + '.ll'); obj = folder / (name + '.o')
                ir.write_text(text, encoding='utf-8')
                run([clang, '--no-default-config', *flags, '-O2', '-c', ir, '-o', obj]); objects.append(obj)
            main = folder / 'main.c'; exe = folder / ('check' + suffix)
            main.write_text('int first(int); int second(int); int shared(int); int main(void){return first(4)==11 && second(4)==11 && shared(4)==11 ? 0 : 1;}', encoding='utf-8')
            run([cc, *host_flags, main, *objects, '-o', exe]); run([exe])


if __name__ == '__main__': unittest.main(verbosity=2)
