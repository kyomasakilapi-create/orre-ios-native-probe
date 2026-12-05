"""準備済み作業コピーのXD全単位を、選択したターゲットの静的オブジェクトまで検査する。"""
import argparse
import hashlib
from collections import Counter
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys

from rewrite_ios_ir import IOS_TRIPLE, bind_render_pre_update_timing, rewrite, rewrite_musyx_interpolation
from xd_win64_ir import WIN64_TARGET, add_stop_check, prepare_wide_converter
from extra_data import NATIVE_DESTRUCTOR
from xd_symbol_refs import data_references
from xd_static_tools import compiler


WINDOWS_OBJECT_SUCCESS = "Windows x64 COFFオブジェクト生成成功"


def prepare_converter(port, path, target=IOS_TRIPLE):
    tools = port / 'tools'
    source = (tools / 'befix.py').read_text(encoding='utf-8')
    address = '''def fn_addr(n):
    n = n.strip('"')
    if n in LOCALS: return LOCALS[n]'''
    descriptor = '    if re.fullmatch(' + repr(NATIVE_DESTRUCTOR) + ', n): return None\n'
    if source.count(address) != 1:
        raise ValueError('固定版変換器の関数アドレス変換が一致しません')
    source = source.replace(address, address.replace('    if n in LOCALS:', descriptor + '    if n in LOCALS:'))
    search = '    import cxxnames'
    if source.count(search) != 1:
        raise ValueError('固定版変換器のシンボル読込みが一致しません')
    source = source.replace(search, f'    sys.path.insert(0, {str(tools)!r})\n' + search)
    if target == WIN64_TARGET:
        source = prepare_wide_converter(source)
    path.write_text(source, encoding='utf-8')
    return path


def audit(root, port, jobs=4, reuse_ir=False, extra_plan=None, allow_variadic=False, clang=None, target=IOS_TRIPLE):
    root, port = Path(root).resolve(), Path(port).resolve()
    if not port.is_relative_to(root / 'build'):
        raise ValueError('原本ではなく、開発環境のbuild内の作業用コピーを指定してください')
    output = root / 'build/native-ios-xd-audit'
    output.mkdir(parents=True, exist_ok=True)
    target_stamp = output / 'target.txt'
    if target_stamp.exists() and target_stamp.read_text(encoding='utf-8').strip() != target:
        raise ValueError('異なるターゲットの出力は別の作業先を指定してください')
    if reuse_ir and target == WIN64_TARGET and not target_stamp.exists():
        raise ValueError('Windowsの変換済み入力がありません')
    converter = prepare_converter(port, output / 'befix-adapted.py', target) if not reuse_ir else None
    target_stamp.write_text(target + '\n', encoding='utf-8')
    build = port / 'build/xd-game'
    mirror = build / 'mirror'
    extra_directory = Path(extra_plan).resolve() if extra_plan else None
    plan = json.loads((extra_directory / 'plan.json').read_text(encoding='utf-8')) if extra_directory else None
    os.environ.update(COLO_GAME='xd', COLO_TARGET='linux', COLO_PORT=port.as_posix(),
                      COLO_MIRROR=mirror.as_posix(), COLO_CLANG=shlex.join(compiler(root, clang)))
    sys.path.insert(0, str(port / 'tools'))
    from cflags import CLANG, GAME_CFLAGS
    platform = "Windows x64 COFF" if target == WIN64_TARGET else "iOS"
    rows, row = [], None
    for line in (build / 'build.ninja').read_text(encoding='utf-8-sig').splitlines():
        match = re.match(r'^build (.*?): ir (.*?) \|', line)
        if line.startswith('build '):
            row = None
        if match:
            row = {'source': match[2].replace('$:', ':').replace('$ ', ' ')}
            rows.append(row)
        elif row is not None and line.startswith('  ') and ' = ' in line:
            key, value = line.strip().split(' = ', 1)
            row[key] = value.replace('$$', '$')

    def run(command, cwd=None):
        result = subprocess.run(list(map(str, command)), cwd=cwd, capture_output=True,
                                text=True, encoding='utf-8', errors='replace', timeout=120)
        return result

    def one(row):
        unit = row['unit']
        work = output / unit
        work.mkdir(exist_ok=True)
        source = Path(row['source'])
        flags = list(GAME_CFLAGS)
        if source.suffix == '.cpp':
            flags = [f for f in flags if f != '-fgnu89-inline'] + ['-x', 'c++', '-std=gnu++11']
        flags += shlex.split(row.get('uflags', '')) + ['-ffp-contract=off', '-ftrivial-auto-var-init=zero']
        result = {'単位': unit, 'ソース': row.get('srcpath', ''), '状態': '未実施'}
        raw, arm, ios, obj, metadata = [work / name for name in ['raw.ll', 'arm.ll', 'ios.ll', 'ios.o', 'rewrite.json']]
        try:
            if not reuse_ir:
                compiled = run(CLANG + flags + ['-S', '-emit-llvm', source, '-o', raw], mirror)
                (work / 'frontend.log').write_text(compiled.stdout + compiled.stderr, encoding='utf-8')
                if compiled.returncode:
                    result.update(状態='フロントエンド失敗', 詳細=compiled.stderr[-1200:]); return result
                converted = run([sys.executable, '-X', 'utf8', '-I', converter, raw, arm,
                                 '--unit', unit, '--srcpath', row['srcpath'], '--syms', row['syms'], '--arm64', '--report', metadata])
                (work / 'befix.log').write_text(converted.stdout + converted.stderr, encoding='utf-8')
                if converted.returncode:
                    result.update(状態='上流変換失敗', 詳細=converted.stderr[-1200:]); return result
            elif not all(path.exists() for path in (raw, arm, metadata)):
                raise ValueError('再利用する検証済みIRがありません: ' + unit)
            text = arm.read_text(encoding='utf-8')
            aliases = set()
            report = json.loads(metadata.read_text(encoding='utf-8'))
            syms = json.loads(Path(row['syms']).read_text(encoding='utf-8'))
            known = data_references(syms, report, row['srcpath'])
            if plan:
                if hashlib.sha256(text.encode()).hexdigest() != plan['inputs'][unit]:
                    raise ValueError('追加データ計画とIRのハッシュが一致しません: ' + unit)
                text = (extra_directory / (unit + '.ll')).read_text(encoding='utf-8')
                known.update(plan['modules'][unit]['data'])
                aliases = set(plan['modules'][unit]['aliases'])
            data, unknown, outside, definitions = {}, [], [], []
            for line in text.splitlines():
                if not line.startswith('@') or line.startswith('@llvm.'):
                    continue
                alias = re.match(r'^@("[^"\n]+"|[-\w.$]+) = .*?\balias ', line)
                if alias and alias[1].strip('"') in aliases: continue
                m = re.match(r'^@("[^"\n]+"|[-\w.$]+) = external (?:(?:dso_local|unnamed_addr|local_unnamed_addr) )*(?:global|constant) ', line)
                if m:
                    name = m[1].strip('"')
                    if name not in known:
                        unknown.append(name)
                    elif not (0x80000000 <= known[name] < 0x81800000 or (plan and 0x10000000 <= known[name] < 0x11000000)):
                        outside.append(name)
                    else:
                        data[name] = known[name]
                else:
                    definitions.append(line.split(' = ', 1)[0])
            issues = []
            for token, name in [('section "colo_fixups"', '初期値のポインター再配置'),
                                ('section "colo_ctors"', 'コンストラクター登録'),
                                ('@llvm.global_ctors', 'LLVM初期化関数'), ('thread_local', 'スレッドローカル'),
                                ('blockaddress(', 'ラベルアドレス'), ('llvm.va_start', '可変引数')]:
                if token in text and not (token == 'llvm.va_start' and allow_variadic): issues.append(name)
            if unknown: issues.append('原作アドレス未登録の外部データ')
            if outside: issues.append('MEM1外のデータ配置')
            if definitions: issues.append('追加データの配置')
            result.update(課題=issues, 未登録データ=unknown, MEM1外データ=outside,
                          追加データ数=len(definitions), 原作データ参照数=len(data),
                          関数定義数=len(re.findall(r'^define ', text, re.M)))
            if issues:
                result['状態'] = platform + '適応の追加実装が必要'; return result
            try:
                if unit == 'port_musyx_dsp':
                    text = rewrite_musyx_interpolation(text)
                if unit == 'game_pxdvs_GSAPI_GSgfxM_render':
                    text = bind_render_pre_update_timing(text)
                if unit == 'game_pokecolo' and target == WIN64_TARGET:
                    text = add_stop_check(text)
                ios.write_text(rewrite(text, data, allow_dispatch=True, allow_extra=bool(plan), function_aliases=aliases,
                                       allow_variadic=allow_variadic, target=target), encoding='utf-8', newline='\n')
            except ValueError as error:
                result.update(状態=platform + '適応失敗', 詳細=str(error)); return result
            backend = run(CLANG + ['--no-default-config', '--target=' + target, '-O2',
                                  '-ffp-contract=off', '-fno-stack-protector', '-Wno-override-module', '-c', ios, '-o', obj])
            (work / 'backend.log').write_text(backend.stdout + backend.stderr, encoding='utf-8')
            if backend.returncode:
                result.update(状態=platform + 'オブジェクト生成失敗', 詳細=backend.stderr[-1200:]); return result
            result.update(状態=WINDOWS_OBJECT_SUCCESS if target == WIN64_TARGET else 'iOSオブジェクト生成成功', バイト数=obj.stat().st_size)
        except subprocess.TimeoutExpired:
            result.update(状態='制限時間超過')
        return result

    results = []
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(one, row) for row in rows]
        for future in as_completed(futures):
            results.append(future.result())
            if len(results) % 50 == 0:
                print(f'{len(results)}/{len(rows)}単位を検査済み', flush=True)
    report = {'段階': '単位ごとの静的コンパイル検査。最終リンク・実行は未実施', 'ターゲット': target,
              '対象': '固定版XD・既存Orreパッチを適用した作業用コピー', '単位数': len(rows),
              '集計': dict(Counter(r['状態'] for r in results)),
              '追加実装の課題件数（重複あり）': dict(Counter(x for r in results for x in r.get('課題', []))),
              '注意': '550単位の原作リストに、上流の除外指定と追加単位を反映した対象。オブジェクト生成成功は実行成功を意味しない。',
              '既存IRの再利用': reuse_ir,
              '追加データ計画の適用': bool(plan),
              '検証済み可変引数適応の許可': allow_variadic,
              '単位別': sorted(results, key=lambda r: r['単位'])}
    destination = root / 'reports/native-ios-xd-static-audit.json'
    destination.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: v for k, v in report.items() if k != '単位別'}, ensure_ascii=False, indent=2))
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    parser.add_argument('--port', required=True)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--reuse-ir', action='store_true', help='同じ固定版ソース・設定の検査済みIRからiOS適応とバックエンドのみ再検査する')
    parser.add_argument('--extra-plan', help='build_extra_pool.pyが生成した計画フォルダー')
    parser.add_argument('--allow-variadic', action='store_true', help='Apple ARM64の専用スタック上で実行する場合の可変引数変換を許可する')
    parser.add_argument('--target', choices=(IOS_TRIPLE, WIN64_TARGET), default=IOS_TRIPLE)
    args = parser.parse_args()
    audit(args.root, args.port, args.jobs, args.reuse_ir, args.extra_plan, args.allow_variadic, args.clang, args.target)
