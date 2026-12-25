"""Compose the verified GC6E01 and XD retail link inputs on one iPhone SDK runner."""
import json
import os
from pathlib import Path
import shlex

from colosseum_symbol_namespace import ObjectSymbols, external_definitions, namespace_plan, rewrite_gc6_objects


# These providers own process-wide guest memory, scheduling or rendering state.
# Both games must call the same implementation. DVD, ARAM, DSP, matrix adapters,
# and title-specific host hooks are kept separate even where their APIs overlap.
SHARED_RUNTIME = (
    'guest_window', 'guest_access', 'runtime_core', 'host_clock', 'function_dispatch',
    'extra_image', 'os_context', 'video', 'os_threads', 'native_thread', 'thread_stack',
    'xd_pad', 'xd_serial',
)
SHARED = {
    **{f'runtime-providers/{name}.o': f'core_{name}.o' for name in SHARED_RUNTIME},
    **{f'gx-fifo-init-provider/{name}.o': f'renderer-check_{name}.o'
       for name in ('xd_fifo', 'xd_fifo_sdk')},
    **{f'gx-fifo-init-provider/{name}.o': f'core_{name}.o'
       for name in ('guest_stack', 'guest_stack_arm64')},
    'thp-providers/xd_thp.o': 'core_xd_thp.o',
    'thp-providers/THPDec.o': 'sms_thp_THPDec.o',
    'thp-providers/THPAudio.o': 'sms_thp_THPAudio.o',
    'guest_bridge.o': 'renderer-check_guest_bridge.o',
    'xd_ai_apple.o': 'core_xd_ai_apple.o',
    'xd_pad_apple.o': 'core_xd_pad_apple.o',
    'dvd-providers/disc_reader.o': 'core_disc_reader.o',
}


def linked_objects(args, directory):
    return [Path(arg) for arg in args if arg.endswith('.o') and Path(arg).is_relative_to(directory)]


def link_inputs(xd_args, xd_root, gc6_root, output, app_objects=()):
    report = json.loads((gc6_root / 'reports/gc6e01-apple-sdk-link.json').read_text(encoding='utf-8'))
    if report['rom_input'] is not False or report['source_commit'] != os.environ.get('GITHUB_SHA', report['source_commit']):
        raise ValueError('GC6E01の検査コミットとディスク入力なしの条件が一致しません')
    stage = report['retail_entry_with_image']
    if ((report['disc_id'], report['linker'], report['source_units']) != ('GC6E01', 'Apple ld', 1633)
            or any(stage[name] != 0 for name in ('exit_code', 'undefined_count', 'duplicate_count'))
            or not stage['dol_entries'] or not report['boot_title_with_retained_registry']['with_extra_image']):
        raise ValueError('GC6E01の製品入口・追加領域の厳格リンク成功が必要です')

    gc6_link, = (gc6_root / 'build').glob('*/retail-entry-with-image.rsp')
    gc6_args = shlex.split(gc6_link.read_text(encoding='utf-8'))
    if gc6_args[gc6_args.index('-e') + 1] != '_orre_gc6e01_retail_enter':
        raise ValueError('GC6E01の製品入口が一致しません')
    xd_archives = {Path(arg) for arg in xd_args if arg.endswith('.a')}
    gc6_archives = {Path(arg) for arg in gc6_args if arg.endswith('.a')}
    if not gc6_archives or xd_archives - gc6_archives != {
        xd_root / 'build/native-ios-runtime-fifo/libOrreRuntime.a'
    } or gc6_archives - xd_archives:
        raise ValueError('両作品は同じMetal・シェーダーアーカイブを使う必要があります')

    xd_runtime = xd_root / 'build/native-ios-runtime-fifo/objects'
    runtime_objects = sorted(xd_runtime.glob('*.o'))
    xd_objects = [*linked_objects(xd_args, xd_root), *runtime_objects, *app_objects]
    xd_names = external_definitions(xd_objects)

    pairs = json.loads(gc6_link.with_suffix('.objects.json').read_text(encoding='utf-8'))
    ordered_gc6 = linked_objects(gc6_args, gc6_root)
    if ordered_gc6 != [Path(row[1]) for row in pairs]:
        raise ValueError('GC6E01の検査済みオブジェクトの順序が一致しません')
    shared = set()
    missing_weak = set()
    game_objects = []
    for (original, _), path in zip(pairs, ordered_gc6, strict=True):
        source = Path(original)
        relative = source.relative_to(gc6_link.parent).as_posix() if source.is_relative_to(gc6_link.parent) else None
        provider = SHARED.get(relative)
        if relative and relative.startswith('dvd-providers/') and Path(relative).stem != 'dvd-init':
            # Both builds use the same SHA-pinned Zstandard sources. Use the XD
            # archive copies, which are already forced in for the common reader.
            if not provider:
                matches = [f'{group}_{source.name}' for group in ('common', 'decompress')
                           if (xd_runtime / f'{group}_{source.name}').is_file()]
                if len(matches) > 1:
                    raise ValueError(f'共有ディスクのZstandard提供元が一意に決まりません: {relative}')
                if matches:
                    provider, = matches
        if provider:
            definitions = ObjectSymbols(path.read_bytes())
            missing = definitions.definitions() - external_definitions([xd_runtime / provider])
            required = missing - definitions.weak_definitions()
            if required:
                raise ValueError(f'共有実装の外部定義が不足しています: {relative}: '
                                 + ', '.join(name.decode('ascii') for name in sorted(required)))
            # Zig and Apple Clang emit different weak C++ template helpers for
            # the same source. A dropped helper must have no unserved caller.
            missing_weak.update(missing)
            if relative in SHARED:
                shared.add(relative)
        else:
            game_objects.append(path)
    if shared != SHARED.keys():
        raise ValueError(f'共有するオブジェクトが不足しています: {sorted(SHARED.keys() - shared)}')

    gc6_names = external_definitions(game_objects)
    unmatched_helpers = missing_weak - gc6_names - xd_names
    if unmatched_helpers:
        for path in game_objects:
            if unavailable := unmatched_helpers & ObjectSymbols(path.read_bytes()).imports():
                raise ValueError('共用ランタイムで未提供の弱い外部参照があります: '
                                 + ', '.join(name.decode('ascii') for name in sorted(unavailable)))
    names = namespace_plan(gc6_names, xd_names & gc6_names, xd_names)
    isolated_objects = rewrite_gc6_objects(game_objects, names, output)
    if xd_names & external_definitions(isolated_objects):
        raise ValueError('作品間のシンボルが分離されていません')
    required = {b'_orre_gc6e01_retail_enter', b'_orre_gc6_native_colo_game_main'}
    if not required <= gc6_names or required & names.keys():
        raise ValueError('製品のGC6E01入口が不足しています')

    frameworks = {name for at, name in enumerate(xd_args) if at and xd_args[at - 1] == '-framework'}
    extra_frameworks = [name for at, name in enumerate(gc6_args)
                        if at and gc6_args[at - 1] == '-framework' and name not in frameworks]
    flags = ['-dead_strip', *map(str, isolated_objects)]
    for framework in dict.fromkeys(extra_frameworks):
        flags.extend(('-framework', framework))
    summary = {'GC6E01生成単位': report['source_units'], 'GC6E01登録DOL関数': stage['dol_entries'],
               'GC6E01分離シンボル': len(names) + stage['namespaced_guest_symbols'],
               '共有ランタイム提供元': len(shared), '共有Metalアーカイブ': 1}
    return flags, summary
