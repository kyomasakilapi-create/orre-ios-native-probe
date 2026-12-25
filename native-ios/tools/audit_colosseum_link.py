"""GC6E01のiOSオブジェクトを厳格リンクし、原作の入口に必要な接続を調べる。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

from colosseum_apple_sdk import (APPLE_LD, build_apple_media, metal_archive, parse_apple_diagnostics,
                                 sdk_link_options)
from colosseum_boot_providers import build_boot_providers
from colosseum_dvd_providers import DVD_ROOTS, build_dvd_providers
from colosseum_error_abi import CALLBACK, DECREMENTER_HANDLER
from colosseum_fade_callbacks import build_fade_callbacks
from colosseum_fight_callbacks import build_fight_callbacks
from colosseum_g1_aliases import build_g1_aliases
from colosseum_gx_archive import build_gx_archive_providers, verify_archive_imports
from colosseum_gx_fifo_init import build_gx_fifo_init_provider
from colosseum_gx_light import build_gx_light_providers
from colosseum_gx_matrix_inputs import build_gx_matrix_input_providers
from colosseum_gx_state import build_gx_state_providers
from colosseum_host_log_cache import build_host_log_cache_providers
from colosseum_registry_aliases import build_registry_aliases
from colosseum_rel_link import LINK_ROOTS, UNIT as REL_HOOK_UNIT, build_rel_link_providers
from colosseum_renderer_ir import compile_abi_sources
from colosseum_scene_callbacks import build_scene_callbacks
from colosseum_sdk_providers import build_sdk_providers
from colosseum_thp import build_thp_providers
from colosseum_boot_callbacks import BOOT_ROOTS
from colosseum_symbol_namespace import external_definitions, namespace_plan, rewrite_gc6_objects
from static_source_plan import source_plan
from xd_static_tools import compiler, compiler_include, linker


BOOT_CALL_ROOTS = ('orre_gc6e01_boot_session_call', 'orre_gc6e01_boot_session_unbind')
BOOT_SESSION_ROOTS = ('orre_gc6e01_boot_session_bind', *BOOT_CALL_ROOTS)
BOOT_SERVICE_ROOTS = ('orre_gc6e01_boot_session_bind_with_functions', *BOOT_CALL_ROOTS)
TITLE_ROOTS = ('fn_80020618', 'titleMenuMain')
RETAIL_ENTRY = 'orre_gc6e01_retail_enter'
RETAIL_PRIVATE = {b'_colo_game_main', b'_orre_compiled_extra', b'_orre_extra_functions', b'_orre_extra_ctors'}
SESSION_PHASES = ('entry_and_title_roots', 'boot_services_and_rel_roots', 'boot_title_services',
                  'boot_title_with_extra_image', 'boot_title_with_retained_registry', 'retail_entry_with_image',
                  'boot_session_and_rel_roots')


def strict_link(command, directory, objects, entry_only, *, apple_options=None, roots=(), name=None,
                entry='colo_game_main'):
    name = name or ('entry-rel' if roots else 'entry' if entry_only else 'all')
    version, variant = apple_options if apple_options else ('18.5', ['--error-limit=0'])
    args = ['-arch', 'arm64', '-platform_version', 'ios', '17.4', version, '-e', '_' + entry,
            '-undefined', 'error', *variant, '-o', str(directory / (name + '.macho'))]
    if entry_only:
        args.append('-dead_strip')
    for symbol in roots:
        args.extend(('-u', '_' + symbol))
    args.extend(map(str, objects))
    response = directory / (name + '.rsp')
    response.write_text('\n'.join(json.dumps(arg, ensure_ascii=False) for arg in args) + '\n', encoding='utf-8')
    linked = subprocess.run([*command, '@' + str(response)], capture_output=True, text=True, errors='replace')
    log = linked.stdout + linked.stderr
    (directory / (name + '.log')).write_text(log, encoding='utf-8')
    if apple_options:
        return parse_apple_diagnostics(log, linked.returncode)
    undefined = sorted(set(re.findall(r'error: undefined symbol: (.+)', log)))
    duplicates = sorted(set(re.findall(r'error: duplicate symbol: (.+)', log)))
    direct = []
    for error in re.split(r'(?=^.*?error: )', log, flags=re.M):
        found = re.search(r'error: undefined symbol: (.+)', error)
        if found and re.search(r'\(symbol _colo_game_main(?:\+0x[0-9a-fA-F]+)?\)', error):
            direct.append(found[1])
    other = re.findall(r'error: (?!undefined symbol:|duplicate symbol:)(.+)', log)
    if other or (linked.returncode and not (undefined or duplicates)):
        raise RuntimeError('厳格リンク診断を完了できませんでした: ' + log[-1600:])
    return {'exit_code': linked.returncode, 'undefined_count': len(undefined), 'duplicate_count': len(duplicates),
            'undefined_symbols': undefined, 'duplicate_symbols': duplicates, 'direct_entry_dependencies': sorted(set(direct))}


def isolate_retail_objects(objects, output):
    def is_object(path):
        return isinstance(path, Path) and path.suffix == '.o'

    inputs = [path for path in objects if is_object(path)]
    mapping = namespace_plan(external_definitions(inputs), RETAIL_PRIVATE)
    rewritten = iter(rewrite_gc6_objects(inputs, mapping, output))
    return [next(rewritten) if is_object(path) else path for path in objects]


def prepared_objects(root, units):
    directory = root / 'build/native-ios-colosseum-link-prepared'
    plan = json.loads((directory / 'manifest.json').read_text(encoding='utf-8'))
    objects = {}
    for row in plan['単位別']:
        unit = row['単位']
        path = (root / row['オブジェクト']).resolve()
        expected = directory / unit if row['変更あり'] else root / 'build/native-ios-colosseum-audit' / unit
        if (unit in objects or path.parent != expected or path.name != 'ios.o' or
                hashlib.sha256(path.read_bytes()).hexdigest() != row['SHA256']):
            raise ValueError('準備済みGC6E01オブジェクトが一致しません: ' + unit)
        objects[unit] = path
    if set(objects) != set(units):
        raise ValueError('準備済みGC6E01オブジェクトの単位一覧が一致しません')
    return [objects[unit] for unit in units]


def replace_units(objects, order, units, replacements):
    for unit, object_file in replacements.items():
        objects[order.index(unit)] = object_file
        ir = object_file.with_suffix('.ll')
        units[unit] = (ir, hashlib.sha256(ir.read_bytes()).hexdigest())


def audit(root, clang=None, ld=None, *, prepared=False, bindings=False, boot_providers=False,
          runtime_headers=None, video_providers=False, input_providers=False, os_utilities=False,
          matrix_providers=False, gx_state_headers=None, iphoneos_sdk=None, renderer_build=None,
          rel_zstd_headers=None):
    root = root.resolve()
    build = root / 'build'
    source = build / 'native-port-colosseum-pin/build'
    audit_dir = build / 'native-ios-colosseum-audit'
    if boot_providers and not prepared:
        raise ValueError('起動接続の診断には提供元を固定したオブジェクトが必要です')
    if runtime_headers and not boot_providers:
        raise ValueError('共有ランタイムの診断には型付きの起動接続が必要です')
    if (video_providers or input_providers or os_utilities or matrix_providers or gx_state_headers or
            rel_zstd_headers) and not runtime_headers:
        raise ValueError('共有実装の診断にはランタイムのヘッダーが必要です')
    if iphoneos_sdk and ld:
        raise ValueError('iPhone SDK診断はXcodeのApple ldを使います')
    if renderer_build and not (iphoneos_sdk and gx_state_headers):
        raise ValueError('固定MetalにはiPhone SDKとGX呼出しのABI照合が必要です')
    suffix = '-runtime' if runtime_headers else '-boot' if boot_providers else '-bound' if bindings else ''
    if video_providers:
        suffix += '-vi'
    if input_providers:
        suffix += '-padsi'
    if os_utilities:
        suffix += '-os'
    if matrix_providers:
        suffix += '-matrix'
    if gx_state_headers:
        suffix += '-gxstate'
    if renderer_build:
        suffix += '-metal'
    if rel_zstd_headers:
        suffix += '-rel'
    directory = build / ('native-ios-colosseum-link' + suffix)
    prepared_manifest = build / 'native-ios-colosseum-link-prepared/manifest.json'
    report = json.loads((root / 'reports/native-ios-colosseum-static-audit.json').read_text(encoding='utf-8'))
    order = [row['unit'] for row in source_plan(source)]
    compiled = {row['単位'] for row in report['単位別'] if row['状態'] == 'iOSオブジェクト生成成功'}
    if len(order) != 1633 or not compiled <= set(order) or 'game_main' not in compiled:
        raise ValueError('固定版GC6E01の生成順・成功単位・原作入口を確認できません')
    if prepared and compiled != set(order):
        raise ValueError('準備済みリンク診断には、全単位のオブジェクト生成成功が必要です')
    objects = prepared_objects(root, order) if prepared else [audit_dir / unit / 'ios.o' for unit in order if unit in compiled]
    rel_index = order.index(REL_HOOK_UNIT) if rel_zstd_headers else None
    original_rel = objects[rel_index] if rel_index is not None else None
    prepared_hash = hashlib.sha256(prepared_manifest.read_bytes()).hexdigest() if prepared else None
    if bindings:
        bound = build / 'native-ios-colosseum-bindings'
        manifest = json.loads((bound / 'manifest.json').read_text(encoding='utf-8'))
        binding = bound / 'bindings.o'
        if (not prepared or manifest['disc_id'] != 'GC6E01' or
                prepared_hash != manifest['prepared_manifest_sha256'] or
                hashlib.sha256(binding.read_bytes()).hexdigest() != manifest['bindings_sha256']):
            raise ValueError('GC6E01の別名接続とリンク入力が一致しません')
        objects.append(binding)
    directory.mkdir(exist_ok=True)
    extra = report['追加データ計画の適用']
    core = Path(__file__).resolve().parents[1] / 'core'
    toolchain = compiler(root, clang)
    runtime = None
    gx_state = None
    gx_archive = None
    if boot_providers:
        provenance = {row['単位']: row['生成IRのSHA256'] for row in json.loads(prepared_manifest.read_bytes())['単位別']}
        index = order.index('game_main')
        objects[index], provider = build_boot_providers(
            objects[index], provenance['game_main'], directory, toolchain, core)
        objects.append(provider)
        if runtime_headers:
            units = {unit: (obj.with_suffix('.ll'), provenance[unit])
                     for unit, obj in zip(order, objects[:len(order)], strict=True)}
            main_ir = objects[index].with_suffix('.ll')
            units['game_main'] = (main_ir, hashlib.sha256(main_ir.read_bytes()).hexdigest())
            changed, providers, runtime = build_sdk_providers(
                units, directory, toolchain, core, runtime_headers,
                video=video_providers, inputs=input_providers, os_utilities=os_utilities,
                matrix_host=source.parent / 'host' if matrix_providers else None,
                volume_port=source.parent if renderer_build else None,
                message_queue_host=source.parent / 'host' if os_utilities else None)
            replace_units(objects, order, units, changed)
            objects.extend(providers)
            if gx_state_headers:
                changed_gx, gx_objects, gx_state = build_gx_state_providers(
                    units, core.parent, source.parent, directory, toolchain, runtime_headers, gx_state_headers,
                    renderer_archive=bool(renderer_build))
                replace_units(objects, order, units, changed_gx)
                objects.extend(gx_objects)
                if renderer_build:
                    archive, shaders = metal_archive(renderer_build)
                    changed_host, host_objects, log_cache = build_host_log_cache_providers(
                        units, core.parent, source.parent, directory, toolchain, runtime_headers, gx_state_headers)
                    replace_units(objects, order, units, changed_host)
                    objects.extend(host_objects)
                    runtime['log_cache'] = log_cache
                    changed_light, gx_light_bridge, light_report = build_gx_light_providers(
                        units, core.parent, source.parent, directory, toolchain, runtime_headers, gx_state_headers)
                    replace_units(objects, order, units, changed_light)
                    changed_mtx, gx_matrix_bridges, matrix_report = build_gx_matrix_input_providers(
                        units, core.parent, source.parent, directory, toolchain, runtime_headers, gx_state_headers)
                    replace_units(objects, order, units, changed_mtx)
                    changed_fifo_init, gx_fifo_providers, fifo_init_report = build_gx_fifo_init_provider(
                        units, core.parent, source.parent, directory, toolchain, runtime_headers, gx_state_headers)
                    replace_units(objects, order, units, changed_fifo_init)
                    memory_source = core.parent / 'renderer-check/guest_bridge.cpp'
                    (_, memory_ir), = compile_abi_sources(core.parent, source.parent, directory, toolchain,
                                                          runtime_headers, gx_state_headers, (memory_source,))
                    gx_memory_bridge = memory_ir.with_suffix('.o')
                    subprocess.run([*toolchain, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                                    '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c',
                                    memory_ir, '-o', gx_memory_bridge], check=True)
                    changed_archive, gx_archive_bridges, gx_archive = build_gx_archive_providers(
                        units, core.parent, source.parent, directory, toolchain, runtime_headers, gx_state_headers, archive)
                    replace_units(objects, order, units, changed_archive)
                    gx_archive['light_bridge'] = light_report
                    gx_archive['matrix_inputs'] = matrix_report
                    gx_archive['fifo_init'] = fifo_init_report
                    thp_objects, thp_calls = build_thp_providers(
                        units, core.parent, source.parent, directory, toolchain, runtime_headers, gx_state_headers)
                    objects.extend(thp_objects)
                    runtime['thp_callers'] = thp_calls
                    changed_g1, g1_aliases = build_g1_aliases(units, directory, toolchain)
                    replace_units(objects, order, units, changed_g1)
                    objects.append(g1_aliases)
                    runtime['g1_alias_units'] = sorted(changed_g1)
                    changed_registry, registry_aliases, registry_count = build_registry_aliases(units, directory, toolchain)
                    replace_units(objects, order, units, changed_registry)
                    if registry_aliases:
                        objects.append(registry_aliases)
                    runtime['registry_aliases'] = {'functions': registry_count, 'units': len(changed_registry)}
                    if extra:
                        registry_text = (build / 'native-ios-colosseum-extra/registry.c').read_text(encoding='utf-8')
                        addresses = json.loads((source / 'syms_main.json').read_bytes())['funcs']
                        changed_fade, fade_aliases, fade_count = build_fade_callbacks(
                            units, registry_text, addresses, directory, toolchain)
                        replace_units(objects, order, units, changed_fade)
                        objects.append(fade_aliases)
                        runtime['fade_callback_aliases'] = fade_count
                        fight_aliases, fight_count = build_fight_callbacks(
                            units, registry_text, addresses, directory, toolchain)
                        objects.append(fight_aliases)
                        runtime['fight_callback_aliases'] = fight_count
                        scene_aliases, scene_count = build_scene_callbacks(
                            units, registry_text, addresses, directory, toolchain)
                        objects.append(scene_aliases)
                        runtime['scene_callback_aliases'] = scene_count
    if extra:
        registry = directory / 'extra-registry.o'
        subprocess.run([*toolchain, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-ffreestanding', '-nostdinc',
                        '-isystem', str(compiler_include(toolchain)), '-I' + str(core), '-c',
                        str(build / 'native-ios-colosseum-extra/registry.c'), '-o', str(registry)], check=True)
        objects.append(registry)
    rel = dvd = None
    if rel_index is not None:
        if objects[rel_index] != original_rel:
            raise ValueError('GC6E01のREL呼出し単位に、未統合の変更が存在します')
        replacement, providers, rel = build_rel_link_providers(
            root, directory / 'rel-providers', clang, core, runtime_headers.resolve(), rel_zstd_headers.resolve(),
            shared_disc_reader=bool(iphoneos_sdk))
        objects[rel_index] = replacement
        objects.extend(providers)
        if iphoneos_sdk:
            changed_dvd, disc_objects, dvd = build_dvd_providers(units, core, directory / 'dvd-providers', rel_zstd_headers)
            replace_units(objects, order, units, changed_dvd)
            objects.extend(disc_objects)
    apple_options = sdk_link_options(iphoneos_sdk) if iphoneos_sdk else None
    command = APPLE_LD if apple_options else linker(root, ld)
    if apple_options and runtime_headers:
        media, options = build_apple_media(core, directory, input_provider=input_providers,
                                           renderer_host=source.parent / 'host' if renderer_build else None)
        objects.extend(media)
        apple_options[1].extend(options)
        runtime['apple_media_units'] = [path.stem for path in media]
    boot_session_included = False
    if renderer_build:
        verify_archive_imports(objects, archive, gx_archive)
        if dvd and 'orre_gc6e01_GXSetDrawDone' in gx_archive['checked_gx_imports']:
            renderer = core.parent / 'renderer-check'
            sources = [renderer / name for name in ('colosseum_boot_session.c', 'colosseum_retail.c')]
            for _, ir in compile_abi_sources(core.parent, source.parent, directory, toolchain,
                                             runtime_headers, gx_state_headers, sources):
                obj = ir.with_suffix('.o')
                subprocess.run([*toolchain, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                                '-ffp-contract=off', '-fno-stack-protector', '-c', ir, '-o', obj], check=True)
                objects.append(obj)
            boot_session_included = True
        objects.extend([*gx_archive_bridges, gx_light_bridge, *gx_matrix_bridges, gx_memory_bridge,
                        *gx_fifo_providers,
                        '-force_load', archive, *shaders])
        apple_options[1].extend(['-lc++', '-lobjc'])
        for framework in ('Metal', 'QuartzCore', 'Foundation', 'CoreFoundation', 'CoreGraphics', 'UIKit'):
            apple_options[1].extend(['-framework', framework])
    result = {'disc_id': 'GC6E01', 'stage': 'strict_link_diagnostic', 'source_units': len(order),
              'compiled_units': len(compiled), 'extra_registry': extra, 'verified_duplicate_providers': prepared,
              'prepared_manifest_sha256': prepared_hash, 'typed_bindings': bindings, 'boot_providers': boot_providers,
              'shared_runtime': runtime, 'linker': 'Apple ld' if apple_options else 'Mach-O LLD',
              'iphoneos_sdk_version': apple_options[0] if apple_options else None,
              'all_objects': strict_link(command, directory, objects, False, apple_options=apple_options),
              'currently_reachable_from_entry': strict_link(command, directory, objects, True, apple_options=apple_options)}
    if gx_state:
        result['gx_state_bindings'] = gx_state
    if gx_archive:
        result['gx_archive_bindings'] = gx_archive
    if rel:
        result['rel_providers'] = rel
        roots = (*LINK_ROOTS, *DVD_ROOTS) if dvd else LINK_ROOTS
        result['entry_and_rel_roots'] = strict_link(command, directory, objects, True,
                                                   apple_options=apple_options, roots=roots)
        if boot_session_included:
            result['title_roots'] = list(TITLE_ROOTS)
            result['entry_and_title_roots'] = strict_link(
                command, directory, objects, True, apple_options=apple_options,
                roots=(*roots, *TITLE_ROOTS), name='entry-title')
            result['boot_session'] = {'test_roots': list(BOOT_SESSION_ROOTS), 'boot_called': False}
            result['boot_services_and_rel_roots'] = strict_link(
                command, directory, objects, True, apple_options=apple_options,
                roots=(*roots, *BOOT_SERVICE_ROOTS), name='boot-services-rel')
            boot_title_roots = (*roots, *BOOT_SERVICE_ROOTS, *TITLE_ROOTS, CALLBACK, DECREMENTER_HANDLER,
                                *BOOT_ROOTS)
            result['boot_title_services'] = strict_link(
                command, directory, objects, True, apple_options=apple_options,
                roots=boot_title_roots, name='boot-title-services')
            image_roots = (*boot_title_roots, 'orre_compiled_extra')
            if extra:
                result['boot_title_with_extra_image'] = strict_link(
                    command, directory, objects, True, apple_options=apple_options,
                    roots=image_roots, name='boot-title-extra-image')
            complete_boot = extra and result['boot_title_with_extra_image']['exit_code'] == 0
            if complete_boot or result['boot_title_services']['exit_code'] == 0:
                from build_colosseum_registry import build as build_registry
                nm = subprocess.check_output(['xcrun', '--sdk', 'iphoneos', 'nm', '-gUj',
                                              directory / ('boot-title-extra-image.macho' if complete_boot else 'boot-title-services.macho')],
                                             text=True)
                live = {name[1:] for name in nm.splitlines() if name.startswith('_')}
                subset = directory / 'boot-title-registry'
                summary = build_registry(root, clang, subset, live_symbols=live)
                original = directory / 'rel-providers/registry/function_registry.o'
                if objects.count(original) != 1:
                    raise ValueError('置き換えるGC6E01の全関数表を確認できません')
                scoped = [subset / 'function_registry.o' if obj == original else obj for obj in objects]
                retained_roots = image_roots if complete_boot else boot_title_roots
                subset_roots = (*retained_roots, *BOOT_SESSION_ROOTS)
                result['boot_title_with_retained_registry'] = strict_link(
                    command, directory, scoped, True, apple_options=apple_options,
                    roots=subset_roots, name='boot-title-retained-registry')
                result['boot_title_with_retained_registry']['dol_entries'] = summary['dol_entries']
                result['boot_title_with_retained_registry']['required_addresses_absent_from_discovery'] = (
                    summary['required_addresses_absent_from_discovery'])
                result['boot_title_with_retained_registry']['with_extra_image'] = bool(complete_boot)
                if extra:
                    product = isolate_retail_objects(scoped, directory / 'retail-namespace')
                    result['retail_entry_with_image'] = strict_link(
                        command, directory, product, True, apple_options=apple_options,
                        name='retail-entry-with-image', entry=RETAIL_ENTRY)
                    if result['retail_entry_with_image']['exit_code'] == 0:
                        pairs = [(str(original), str(isolated))
                                 for original, isolated in zip(scoped, product, strict=True)
                                 if isinstance(original, Path) and original.suffix == '.o']
                        (directory / 'retail-entry-with-image.objects.json').write_text(
                            json.dumps(pairs, indent=2) + '\n', encoding='utf-8')
                    result['retail_entry_with_image']['namespaced_guest_symbols'] = len(RETAIL_PRIVATE)
                    result['retail_entry_with_image']['dol_entries'] = summary['dol_entries']
            result['boot_session_and_rel_roots'] = strict_link(
                command, directory, objects, True, apple_options=apple_options,
                roots=(*roots, *BOOT_SESSION_ROOTS), name='boot-session-rel')
    if dvd:
        result['dvd_init_provider'] = dvd
        dvd_symbols = {'_DVDInit', *('_' + symbol for symbol in DVD_ROOTS)}
        phases = ['all_objects', 'currently_reachable_from_entry', 'entry_and_rel_roots']
        if boot_session_included:
            phases.extend(phase for phase in SESSION_PHASES if phase in result)
        for phase in phases:
            link = result[phase]
            conflicts = dvd_symbols.intersection(link['undefined_symbols'] + link['duplicate_symbols'])
            if conflicts:
                raise ValueError('GC6E01のDVDサービスを一意にリンクできません: ' + phase + ' ' + str(sorted(conflicts)))
    report_path = root / 'reports' / ('colosseum-static-link' + suffix + '.json')
    report_path.write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    labels = ('all_objects', 'currently_reachable_from_entry') + (('entry_and_rel_roots',) if rel else ())
    if boot_session_included:
        labels += tuple(label for label in SESSION_PHASES if label in result)
    for label in labels:
        counts = result[label]
        print(f'{label}: 未解決 {counts["undefined_count"]}、重複 {counts["duplicate_count"]}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--prepared', action='store_true', help='型が一致する重複の提供元を固定したオブジェクトで診断する')
    parser.add_argument('--bindings', action='store_true', help='型を照合した別名接続も使用する')
    parser.add_argument('--boot-providers', action='store_true', help='アリーナとARAMの型付き起動接続を追加する')
    parser.add_argument('--runtime-headers', type=Path, help='共有Cランタイムのコンパイルに使うDarwinヘッダー')
    parser.add_argument('--video-providers', action='store_true', help='ABIが一致するVIとOSコンテキストの共有実装を追加する')
    parser.add_argument('--input-providers', action='store_true', help='呼出ABIを照合したPADとSIの共有実装を追加する')
    parser.add_argument('--os-utilities', action='store_true', help='ABIが一致するロックドキャッシュと日付時刻の共有実装を追加する')
    parser.add_argument('--matrix-providers', action='store_true', help='ビッグエンディアンの投影行列に共有実装を追加する')
    parser.add_argument('--gx-state-headers', type=Path, help='既存GXスカラー実装の診断に使う固定libc++ヘッダー')
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--linker', help='Mach-O用LLDのコマンド。例: ld64.lld')
    parser.add_argument('--iphoneos-sdk', type=Path, help='XcodeのApple ldとiPhone実機SDKのlibSystemで診断する')
    parser.add_argument('--renderer-build', type=Path, help='ABI照合後に固定のiPhone向けMetalアーカイブをリンクする')
    parser.add_argument('--rel-zstd-headers', type=Path, help='GC6E01のRELを厳格リンクし、固定Zstandardのヘッダーを使う')
    args = parser.parse_args()
    audit(args.root, args.clang, args.linker, prepared=args.prepared, bindings=args.bindings,
          boot_providers=args.boot_providers, runtime_headers=args.runtime_headers,
          video_providers=args.video_providers, input_providers=args.input_providers, os_utilities=args.os_utilities,
          matrix_providers=args.matrix_providers, gx_state_headers=args.gx_state_headers, iphoneos_sdk=args.iphoneos_sdk,
          renderer_build=args.renderer_build, rel_zstd_headers=args.rel_zstd_headers)
