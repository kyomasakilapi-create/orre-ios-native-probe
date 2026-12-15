"""準備済み作業コピーの全単位を、iOS静的オブジェクトまで検査する。実行・配布はしない。"""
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

from colosseum_g1_aliases import normalize_playtime
from rewrite_ios_ir import bind_render_pre_update_timing, original_data_address, rewrite
from xd_pcm_source import (adapt_battle_audio_trace, adapt_bgm_refill_trace, adapt_colosseum_musyx_callback, adapt_frame_fifo_submit,
                           adapt_mix_cry_cue, adapt_mix_fx_allocation, adapt_mix_sound_cue, adapt_musyx_callback,
                           adapt_musyx_jump_probe, adapt_musyx_pcm, adapt_musyx_stream)
from xd_japanese_source import (adapt_japanese_dialogue, adapt_japanese_lookup, adapt_japanese_menu, adapt_title_sprite_trace, adapt_trainer_battle,
                                adapt_official_archive_origin, adapt_official_deck, adapt_official_trainer, adapt_official_boot_banks, adapt_official_floor_banks)
from xd_field_save_source import FIELD_SAVE_ADAPTERS
from colosseum_symbol_refs import data_references as colosseum_data, rel_ranges
from extra_data import NATIVE_DESTRUCTOR
from static_source_plan import source_plan
from xd_symbol_refs import data_references
from xd_static_tools import compiler


def prepare_converter(port, path):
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
    path.write_text(source, encoding='utf-8')
    return path


def audit(root, port, jobs=4, reuse_ir=False, extra_plan=None, allow_variadic=False, clang=None, *, game='xd'):
    root, port = Path(root).resolve(), Path(port).resolve()
    if not port.is_relative_to(root / 'build'):
        raise ValueError('原本ではなく、開発環境のbuild内の作業用コピーを指定してください')
    if game not in ('xd', 'colosseum'):
        raise ValueError('ゲームが対応範囲外です')
    xd = game == 'xd'
    output = root / f'build/native-ios-{game}-audit'
    output.mkdir(parents=True, exist_ok=True)
    converter = prepare_converter(port, output / 'befix-ios.py') if xd and not reuse_ir else port / 'tools/befix.py'
    build = port / ('build/xd-game' if xd else 'build')
    mirror = build / 'mirror'
    placements = {} if xd else rel_ranges(build)
    extra_directory = Path(extra_plan).resolve() if extra_plan else None
    plan = json.loads((extra_directory / 'plan.json').read_text(encoding='utf-8')) if extra_directory else None
    os.environ.update(COLO_GAME=game, COLO_TARGET='linux', COLO_PORT=port.as_posix(),
                      COLO_MIRROR=mirror.as_posix(), COLO_CLANG=shlex.join(compiler(root, clang)))
    sys.path.insert(0, str(port / 'tools'))
    from cflags import CLANG, GAME_CFLAGS
    rows = source_plan(build)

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
                if xd:
                    if unit == 'port_musyx_dsp':
                        adapted = work / source.name
                        adapted.write_text(adapt_musyx_jump_probe(adapt_musyx_pcm(source.read_text(encoding='utf-8'))),
                                           encoding='utf-8')
                        source = adapted
                    audio_adapter = {'musyx_runtime_hw_dolphin': adapt_musyx_callback,
                                     'musyx_runtime_stream': adapt_musyx_stream,
                                     'musyx_runtime_synth': adapt_mix_fx_allocation,
                                     'game_pxdvs_GSAPI_GSsnd_sndStream': adapt_bgm_refill_trace,
                                     'game_pxdvs_GSAPI_GSsnd_GSsnd': adapt_mix_sound_cue,
                                     'game_pxdvs_app_fight_fightPokemon': adapt_mix_cry_cue}.get(unit)
                    if audio_adapter:
                        adapted = work / source.name
                        adapted.write_text(audio_adapter(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    if unit == 'game_pxdvs_app_fight_fightSeq_fightSeqWSWaza':
                        adapted = work / source.name
                        adapted.write_text(adapt_battle_audio_trace(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    if unit == 'game_pxdvs_GSAPI_GSgfxM_gpu':
                        adapted = work / source.name
                        adapted.write_text(adapt_frame_fifo_submit(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    if unit == 'game_pxdvs_GSAPI_GSmsg_GSmsg':
                        adapted = work / source.name
                        adapted.write_text(adapt_japanese_lookup(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    if unit == 'game_pxdvs_app_menu_winMsg':
                        adapted = work / source.name
                        adapted.write_text(adapt_japanese_dialogue(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    if unit == 'game_pxdvs_app_menu_window':
                        adapted = work / source.name
                        adapted.write_text(adapt_japanese_menu(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    origin_adapter = {'game_pokecolo': adapt_official_boot_banks,
                                      'game_pxdvs_app_deck_deck': adapt_official_deck,
                                      'game_pxdvs_app_menu_winSprite': adapt_title_sprite_trace,
                                      'game_pxdvs_app_fight_fightTrainer': adapt_official_trainer,
                                      'game_pxdvs_app_fight_fight': adapt_trainer_battle,
                                      'game_floorRead': adapt_official_floor_banks,
                                      'game_pxdvs_GSAPI_GSfsys_GSfsys2': adapt_official_archive_origin}.get(unit)
                    if origin_adapter:
                        adapted = work / source.name
                        adapted.write_text(origin_adapter(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    if unit in FIELD_SAVE_ADAPTERS:
                        adapted = work / source.name
                        adapted.write_text(FIELD_SAVE_ADAPTERS[unit](source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
                    if unit in FIELD_SAVE_ADAPTERS:
                        flags += ['-I', Path(__file__).resolve().parents[1] / 'core']
                else:
                    audio_adapter = {'port_musyx_dsp': adapt_musyx_pcm,
                                     'musyx_runtime_hw_dolphin': adapt_colosseum_musyx_callback}.get(unit)
                    if audio_adapter:
                        adapted = work / source.name
                        adapted.write_text(audio_adapter(source.read_text(encoding='utf-8')), encoding='utf-8')
                        source = adapted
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
            if xd:
                audio_hook = {'musyx_runtime_hw_dolphin': 'orre_xd_audio_synth_callback',
                              'musyx_runtime_stream': 'orre_xd_audio_stream_backlog',
                              'musyx_runtime_synth': 'orre_xd_audio_fx_fail',
                              'game_pxdvs_GSAPI_GSsnd_sndStream': 'orre_xd_audio_bgm_refill_wait',
                              'game_pxdvs_GSAPI_GSsnd_GSsnd': 'orre_xd_mix_probe_cue',
                              'game_pxdvs_app_fight_fightPokemon': 'orre_xd_mix_probe_cry'}.get(unit)
                if audio_hook and f'call void @{audio_hook}(' not in text:
                    raise ValueError('音声計測の既存IRを再生成してください: ' + unit)
                if unit == 'musyx_runtime_hw_dolphin' and 'call void @orre_xd_audio_musyx_ring(' not in text:
                    raise ValueError('MusyXの転送バッファーの既存IRを再生成してください')
                if unit == 'port_musyx_dsp' and any(f'call void @{name}(' not in text
                                                   for name in ('orre_xd_musyx_output', 'orre_xd_musyx_voices',
                                                                'orre_xd_mix_probe_voice', 'orre_xd_mix_probe_aux')):
                    raise ValueError('MusyXの既存IRを再生成してください')
                if unit == 'game_pxdvs_GSAPI_GSgfxM_gpu' and 'call void @orre_xd_GXSubmitFrameFifo(' not in text:
                    raise ValueError('フレームFIFOの既存IRを再生成してください')
                if unit == 'game_pxdvs_app_fight_fightSeq_fightSeqWSWaza' and 'call void @orre_xd_audio_move(' not in text:
                    raise ValueError('技の既存IRを再生成してください')
            elif unit == 'port_musyx_dsp' and any(f'call void @{name}(' not in text
                                                   for name in ('orre_xd_musyx_output', 'orre_xd_musyx_voices')):
                raise ValueError('GC6E01のMusyXミックス用IRを再生成してください')
            elif unit == 'musyx_runtime_hw_dolphin' and any(f'call void @{name}(' not in text
                                                           for name in ('orre_xd_audio_synth_callback', 'orre_xd_audio_musyx_ring')):
                raise ValueError('GC6E01のMusyX DMA通知用IRを再生成してください')
            aliases = set()
            report = json.loads(metadata.read_text(encoding='utf-8'))
            syms = json.loads(Path(row['syms']).read_text(encoding='utf-8'))
            regions = ()
            if xd:
                known = data_references(syms, report, row['srcpath'])
            else:
                known = colosseum_data(syms, report, row['srcpath'], text)
                if row['srcpath'].startswith('rel/'):
                    regions = placements[row['srcpath'].split('/')[1]]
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
                    elif not (original_data_address(known[name], regions) or (plan and 0x10000000 <= known[name] < 0x11000000)):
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
                result['状態'] = 'iOS適応の追加実装が必要'; return result
            try:
                if xd and unit == 'game_pxdvs_GSAPI_GSgfxM_render':
                    text = bind_render_pre_update_timing(text)
                text = rewrite(text, data, allow_dispatch=True, allow_extra=bool(plan), function_aliases=aliases,
                               allow_variadic=allow_variadic, rel_ranges=regions)
                if not xd and unit == 'game_main':
                    text = normalize_playtime(text)
                ios.write_text(text, encoding='utf-8', newline='\n')
            except ValueError as error:
                result.update(状態='iOS適応失敗', 詳細=str(error)); return result
            backend = run(CLANG + ['--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                                  '-ffp-contract=off', '-fno-stack-protector', '-Wno-override-module', '-c', ios, '-o', obj])
            (work / 'backend.log').write_text(backend.stdout + backend.stderr, encoding='utf-8')
            if backend.returncode:
                result.update(状態='iOSオブジェクト生成失敗', 詳細=backend.stderr[-1200:]); return result
            result.update(状態='iOSオブジェクト生成成功', バイト数=obj.stat().st_size)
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
    report = {'段階': 'iOSの単位ごとの静的コンパイル検査。最終リンク・実行は未実施',
              '対象': ('固定版XD・既存Orreパッチを適用した作業用コピー' if xd else
                       '固定版GC6E01・上流の移植パッチを適用した作業用コピー'), '単位数': len(rows),
              '集計': dict(Counter(r['状態'] for r in results)),
              '追加実装の課題件数（重複あり）': dict(Counter(x for r in results for x in r.get('課題', []))),
              '注意': ('550単位の原作リストに、上流の除外指定と追加単位を反映した対象。オブジェクト生成成功は実行成功を意味しない。' if xd else
                       'DOLと確認済みREL配置を使って単位別に検査。RELローダー、関数表、SDKとの最終リンクは別途必要。'),
              '既存IRの再利用': reuse_ir,
              '追加データ計画の適用': bool(plan),
              '検証済みApple可変引数適応の許可': allow_variadic,
              '単位別': sorted(results, key=lambda r: r['単位'])}
    destination = root / f'reports/native-ios-{game}-static-audit.json'
    destination.write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: v for k, v in report.items() if k != '単位別'}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    parser.add_argument('--port', required=True)
    parser.add_argument('--game', choices=('xd', 'colosseum'), default='xd')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--reuse-ir', action='store_true', help='同じ固定版ソース・設定の検査済みIRからiOS適応とバックエンドのみ再検査する')
    parser.add_argument('--extra-plan', help='build_extra_pool.pyが生成した計画フォルダー')
    parser.add_argument('--allow-variadic', action='store_true', help='Apple ARM64の専用スタック上で実行する場合の可変引数変換を許可する')
    args = parser.parse_args()
    audit(args.root, args.port, args.jobs, args.reuse_ir, args.extra_plan, args.allow_variadic, args.clang, game=args.game)
