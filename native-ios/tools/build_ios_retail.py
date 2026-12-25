"""承認済みのMac CIで合成試験を行い、本人専用の原作起動候補を作成する。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import shlex
import shutil
import struct
import subprocess
import zipfile

NATIVE = Path(__file__).resolve().parents[1]
APP = NATIVE / 'app'
EXPANDED = APP / 'expanded'
EXECUTABLE = 'OrreAssetFreeProbe'
BUNDLE_ID = 'dev.orre.assetfreeprobe'
RETAIL_INFO = plistlib.loads((EXPANDED / 'Info.plist').read_bytes())
VERSION = RETAIL_INFO['CFBundleShortVersionString']
BUILD = RETAIL_INFO['CFBundleVersion']
IPA_NAME = f'{EXECUTABLE}-{VERSION}-b{BUILD}-unsigned.ipa'
PREFIX = f'Payload/{EXECUTABLE}.app/'
REPORT_NAME = 'native-ios-xd-device-boot.json'
LICENSES = {
    'Probe-MIT-LICENSE.txt', 'ZSTD_LICENSE.txt', 'Inter-LICENSE.txt',
    'DOLPHIN_SDK_LICENSE.txt', 'PORT_HEADERS_LICENSE.txt', 'GLSLANG_LICENSE.txt',
    'SPIRV_CROSS_LICENSE.txt', 'KHRONOS_GL_NOTICE.txt',
}
BUNDLE_FILES = {'Info.plist', EXECUTABLE, 'probe.metallib'} | LICENSES
XD_TEXT_PACK_SOURCES = [EXPANDED / name for name in ('xd_text_pack.m', 'xd_text_pack_store.m')]
XD_MESSAGE_SOURCE = NATIVE / 'core/xd_message_source.c'


def run(*command):
    return subprocess.check_output(list(map(str, command)), text=True).strip()


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8'))


def test_mac_disc(work, zstd):
    from build_disc_library import build as build_disc_library
    from check_runtime_services import check as check_dvd_services

    fixture = bytearray(0x4000)
    fixture[:6] = b'GC6E01'
    struct.pack_into('>I', fixture, 0x1c, 0xc2339f3d)
    name = b'fixture.dat\0'
    fst_size = 24 + len(name)
    struct.pack_into('>4I', fixture, 0x420, 0x1000, 0x2000, fst_size, fst_size)
    struct.pack_into('>I', fixture, 0x1000, 0x100)
    struct.pack_into('>I', fixture, 0x1048, 0x80003100)
    struct.pack_into('>I', fixture, 0x1090, 4)
    struct.pack_into('>I', fixture, 0x10e0, 0x80003100)
    struct.pack_into('>6I', fixture, 0x2000, 0x01000000, 0, 2, 0, 0x2400, 4)
    fixture[0x2018:0x2018 + len(name)] = name
    fixture[0x2400:0x2404] = b'AB12'
    image = work / 'synthetic.iso'
    image.write_bytes(fixture)
    library = build_disc_library(NATIVE, zstd, work / 'host-disc')
    clang = ['xcrun', '--sdk', 'macosx', 'clang', '-fobjc-arc', '-O2', '-DORRE_DISC_IMPORT_SELFTEST=1',
             '-I', NATIVE / 'core', '-I', APP, '-I', EXPANDED]
    records = {}
    for key, sources, prefix in (
        ('ディスク取り込み', [EXPANDED / 'disc_import_test.m'], 'PASS: disc import '),
        ('原作のディスク選択', [NATIVE / 'tests/xd_disc_open_test.m', APP / 'xd_disc_open.m',
                       EXPANDED / 'disc_import.m'], 'PASS: retail disc opening '),
    ):
        runner = work / f'host-check-{len(records)}'
        run(*clang, *sources, EXPANDED / 'disc_policy.c', library, '-framework', 'Foundation', '-o', runner)
        result = run(runner, image)
        if not result.startswith(prefix):
            raise RuntimeError('Macでのディスク検査が結果を返しませんでした')
        records[key] = result
        print(result, flush=True)
    records['DVD制御と非同期読み込み'] = check_dvd_services(library, both_titles=True)
    pack = work / 'host-pack-save'
    run('xcrun', '--sdk', 'macosx', 'clang', '-fobjc-arc', '-O2', '-DORRE_PACK_SELFTEST=1',
        EXPANDED / 'main.m', '-framework', 'Foundation', '-o', pack)
    result = run(pack)
    if not result.startswith('PASS: native pack '):
        raise RuntimeError('Macでの既存の保存形式・選択パックの検査が失敗しました')
    records['既存の保存形式と選択パック'] = result
    print(result, flush=True)
    xd_pack = work / 'host-xd-text-pack'
    run(*clang, EXPANDED / 'xd_text_pack_test.m', *XD_TEXT_PACK_SOURCES, XD_MESSAGE_SOURCE,
        library, '-framework', 'Foundation', '-o', xd_pack)
    result = run(xd_pack)
    if not result.startswith('PASS: XD text pack '):
        raise RuntimeError('MacでのXD独自訳パック検査が結果を返しませんでした')
    records['XD独自訳パックの照合と保存'] = result
    print(result, flush=True)
    xd_font = work / 'host-xd-font-bank'
    run('xcrun', '--sdk', 'macosx', 'clang', '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-I', NATIVE / 'core', NATIVE / 'tests/xd_font_bank_test.c', NATIVE / 'core/xd_font_bank.c', '-o', xd_font)
    result = run(xd_font)
    if not result.startswith('PASS: XD font bank '):
        raise RuntimeError('MacでのXD字形バンク生成試験が結果を返しませんでした')
    records['XD独自訳向けの合成字形バンク'] = result
    japanese = work / 'host-xd-japanese'
    run('xcrun', '--sdk', 'macosx', 'clang', '-std=c11', '-Wall', '-Wextra', '-Werror',
        '-I', NATIVE / 'core', NATIVE / 'tests/xd_japanese_test.c',
        *(NATIVE / 'core' / name for name in ('xd_font_bank.c', 'xd_japanese_fonts.c', 'xd_japanese_measure.c',
             'xd_official_text.c', 'xd_message_source.c')), '-o', japanese)
    records['XD日本語の字形読込・制御・行幅'] = run(japanese)
    print(records['XD日本語の字形読込・制御・行幅'], flush=True)
    slots = work / 'host-xd-field-slots'
    run(*clang, '-DORRE_RUNTIME_BUILD', NATIVE / 'tests/xd_field_slots_test.m', APP / 'xd_field_slots.m',
        *(NATIVE / 'core' / f'{name}.c' for name in ('xd_field_save', 'guest_window', 'guest_access', 'runtime_core', 'host_clock')),
        '-framework', 'Foundation', '-o', slots)
    records['XDフィールドの保存枠と再起動後の復元'] = run(slots)
    print(records['XDフィールドの保存枠と再起動後の復元'], flush=True)
    print(result, flush=True)
    return records


def test_mac_boot_log(work):
    runner = work / 'host-startup-log'
    run('xcrun', '--sdk', 'macosx', 'clang', '-fobjc-arc', '-O2', '-I', APP,
        NATIVE / 'tests/xd_boot_log_test.m', APP / 'xd_boot_log.m',
        '-framework', 'Foundation', '-framework', 'CoreGraphics', '-framework', 'ImageIO', '-o', runner)
    result = run(runner)
    if not result.startswith('PASS: startup log '):
        raise RuntimeError('Macでの起動ログ検査が結果を返しませんでした')
    print(result, flush=True)
    return result


def compile_app(app, work, root, renderer_source, colosseum_root=None):
    sdk = run('xcrun', '--sdk', 'iphoneos', '--show-sdk-path')
    xcrun = ['xcrun', '--sdk', 'iphoneos']
    includes = [APP, EXPANDED, NATIVE / 'core', NATIVE / 'renderer-check',
                renderer_source / 'ext/sms_gx/include', renderer_source / 'ext/sms_gx/src']
    flags = ['-arch', 'arm64', '-isysroot', sdk, '-miphoneos-version-min=17.4', '-O2', '-DORRE_RUNTIME_BUILD=1']
    for include in includes:
        flags.extend(('-I', include))
    objects = []
    sources = [EXPANDED / name for name in ('main.m', 'runtime_check.c', 'disc_import.m', 'disc_policy.c')]
    sources += XD_TEXT_PACK_SOURCES + [XD_MESSAGE_SOURCE, APP / 'xd_japanese_session.m', APP / 'xd_field_slots.m']
    sources += [NATIVE / 'core' / name for name in ('xd_font_bank.c', 'xd_japanese_fonts.c', 'xd_japanese_measure.c',
                                                     'xd_official_text.c')]
    if colosseum_root:
        flags.append('-DORRE_GC6E01_RETAIL=1')
    else:
        sources.append(NATIVE / 'core/colosseum_boot_abi.c')
    sources += [APP / 'xd_disc_open.m', APP / 'xd_boot_log.m', APP / 'xd_retail_view.mm', APP / 'xd_touch_view.m', NATIVE / 'renderer-check/xd_bootstrap.c']
    for source in sources:
        obj = work / f'{source.stem}.o'
        compiler = 'clang++' if source.suffix == '.mm' else 'clang'
        language = {'c': ['-std=c11'], 'm': ['-std=gnu11', '-fobjc-arc'], 'mm': ['-std=c++17', '-fobjc-arc']}
        run(*xcrun, compiler, *flags, *language[source.suffix[1:]], '-c', source, '-o', obj)
        objects.append(obj)
    args = shlex.split((root / 'build/native-ios-xd-extra/link.rsp').read_text(encoding='utf-8'))
    entry = args.index('-e') + 1
    if args[entry] != '_colo_game_main' or args[args.index('-undefined') + 1] != 'error':
        raise RuntimeError('全体厳格リンクの入力を確認できません')
    args[entry] = '_main'
    args[args.index('-o') + 1] = str(app / EXECUTABLE)
    dual = None
    if colosseum_root:
        from dual_retail_link import link_inputs
        gc6_flags, dual = link_inputs(args, root, colosseum_root, work / 'colosseum-objects', objects)
        args.extend(gc6_flags)
    response = work / 'device-link.rsp'
    response.write_text('\n'.join(json.dumps(str(arg), ensure_ascii=False) for arg in [*args, *objects]) + '\n',
                        encoding='utf-8')
    run(*xcrun, 'ld', '@' + str(response), '-no_adhoc_codesign',
        '-framework', 'MetalKit', '-framework', 'UniformTypeIdentifiers', '-framework', 'AVFoundation', '-framework', 'Network',
        '-framework', 'CoreGraphics', '-framework', 'ImageIO', '-framework', 'QuartzCore')
    shader = work / 'probe.air'
    run(*xcrun, 'metal', '-std=ios-metal2.3', '-mios-version-min=17.4',
        '-c', EXPANDED / 'preview.metal', '-o', shader)
    run(*xcrun, 'metallib', shader, '-o', app / 'probe.metallib')
    return dual


def copy_licenses(app, root, renderer_source, renderer_build):
    runtime = root / 'build/native-ios-runtime-fifo'
    notices = {'Probe-MIT-LICENSE.txt': NATIVE / 'LICENSE',
               'ZSTD_LICENSE.txt': runtime / 'ZSTD_LICENSE.txt',
               'Inter-LICENSE.txt': runtime / 'Inter-LICENSE.txt',
               'DOLPHIN_SDK_LICENSE.txt': renderer_source / 'ext/dolphin_sdk/LICENSE',
               'PORT_HEADERS_LICENSE.txt': renderer_source / 'ext/port_headers/LICENSE'}
    for name, pattern in (
        ('GLSLANG_LICENSE.txt', '_vkdeps/glslang-15.0.0.tar.gz.d/*/LICENSE.txt'),
        ('SPIRV_CROSS_LICENSE.txt', '_vkdeps/spirv-cross-1.3.296.0.tar.gz.d/*/LICENSE'),
    ):
        path, = renderer_build.glob(pattern)
        notices[name] = path
    for name, path in notices.items():
        shutil.copyfile(path, app / name)
    blocks = []
    for name in ('GL/glcorearb.h', 'KHR/khrplatform.h'):
        header = (renderer_source / 'ext/sms_gx/third_party' / name).read_text(encoding='utf-8')
        blocks.append('/*' + header.split('/*', 1)[1].split('*/', 1)[0] + '*/\n')
    (app / 'KHRONOS_GL_NOTICE.txt').write_text('\n'.join(blocks), encoding='utf-8')


def inspect_ipa(ipa, *, colosseum_dol_entries=None):
    with zipfile.ZipFile(ipa) as archive:
        names = archive.namelist()
        if len(names) != len(BUNDLE_FILES) or set(names) != {PREFIX + name for name in BUNDLE_FILES} or archive.testzip():
            raise RuntimeError('IPAの同梱物またはCRCが不一致です')
        info = plistlib.loads(archive.read(PREFIX + 'Info.plist'))
        if (info.get('CFBundleIdentifier'), info.get('CFBundleExecutable'), info.get('CFBundleShortVersionString'),
                info.get('CFBundleVersion'), info.get('CFBundleSupportedPlatforms'), info.get('UIFileSharingEnabled')) != (
                BUNDLE_ID, EXECUTABLE, VERSION, BUILD, ['iPhoneOS'], True):
            raise RuntimeError('IPAの識別子・版・対象プラットフォームまたはファイル共有が不一致です')
        data = archive.read(PREFIX + EXECUTABLE)
    if struct.unpack_from('<IIII', data) != (0xfeedfacf, 0x100000c, 0, 2):
        raise RuntimeError('IPAにiPhone用arm64のMach-O実行ファイルがありません')
    count, size = struct.unpack_from('<II', data, 16)
    at = 32
    ios = False
    for _ in range(count):
        command, length = struct.unpack_from('<II', data, at)
        if length < 8 or not at + length <= 32 + size <= len(data) or command == 0x1d:
            raise RuntimeError('Mach-Oのロードコマンドが不正か、署名が含まれています')
        if command == 0x19:
            for protection in struct.unpack_from('<ii', data, at + 56):
                if protection & 6 == 6:
                    raise RuntimeError('書き込みと実行を同時に許可するセグメントがあります')
        if command == 0x32:
            ios = struct.unpack_from('<I', data, at + 8)[0] == 2
        at += length
    if not ios or at != 32 + size:
        raise RuntimeError('Mach-Oの対象が実機iOSと一致しません')
    if colosseum_dol_entries is not None:
        from colosseum_ipa_registry import verify_ipa_boot_registry
        verify_ipa_boot_registry(data, colosseum_dol_entries)
    return hashlib.sha256(data).hexdigest()


def build(root, zstd, renderer_source, renderer_build, output, colosseum_root=None):
    reports = root / 'reports'
    strict = read_json(reports / 'native-ios-xd-link-metal.json')
    if (strict['未解決シンボル数'], strict['リンク終了コード'], strict['入力単位数']) != (0, 0, 552):
        raise RuntimeError('原作552単位のiPhone向け厳格リンク成功が必要です')
    host = read_json(reports / 'native-macos-xd-startup.json')
    if not all(host[key] for key in ('macOS厳格リンク', 'Metal初期化', '固定版の起動メモリー配置', '合成PAD入力', '無ディスク90秒連続検証',
                                     '描画の例外ベクターコピー', 'XFB用FIFOの原作接続', '描画計測の同期通知',
                                     '材質クラスの継承初期化', '描画FIFOの連続転送',
                                     '補助スレッドの再走査とXFBコピー', '映像出力とMetal画素の受け渡し',
                                     '警告画面の時間切れ', 'ロゴのフェード進行', '合成PCMの音声DMA', 'ADPCM予測値のバッファー読み取り',
                                     '合成MusyX混合の計測', '描画負荷4秒と停止14秒の音声DMA毎秒200回', 'Metal API Validation付きのFIFO再入・AI期限',
                                     'AudioConverterの32kHzから48kHzへの合成PCM変換',
                                     '描画レイヤーのFIFO解放と再利用', 'FIFO診断の安全な継続と停止',
                                     'EFB・XFB・VIの画素診断', 'TEV設定とテクスチャ変換の診断', '警告画面のA入力',
                                     '原作形式のテクスチャ記述子と描画', '合成照明のBP・XFとMetalの画素',
                                     '警告画面相当の自作2DリストとMetal完了・VI')):
        raise RuntimeError('Macの無ディスク起動基盤とMetal検査の成功が必要です')
    if not host['AudioConverterの32kHzから48kHzへの合成PCM変換'].get('bluetooth_resume'):
        raise RuntimeError('MacでBluetooth復帰時のPCM整理の合成検査が必要です')
    output.mkdir()
    tests = test_mac_disc(output, zstd)
    logs = test_mac_boot_log(output)
    app = output / PREFIX
    app.mkdir(parents=True)
    dual = compile_app(app, output, root, renderer_source, colosseum_root)
    info = dict(RETAIL_INFO)
    notice = (NATIVE / 'LICENSE').read_text(encoding='utf-8')
    dependencies = read_json(NATIVE.parent / 'cloud/dependencies.lock.json')['repositories']
    commits = {row['path']: row['commit'] for row in dependencies}
    pins = (f"GXXE01 rev0 / XD {commits['repos/Pokemon-XD-Decomp']} / "
            f"port {commits['repos/pokemon-colosseum']} / GX {read_json(NATIVE / 'tools/metal-renderer-pins.json')['固定コミット']}")
    info.update({'OrreThirdPartyLicense': notice, 'NSHumanReadableCopyright': notice.splitlines()[2],
                 'OrreRuntimePins': pins,
                 'OrreMacCoverage': 'Metal API Validation付きの合成FIFO再入と音声DMA、自作2Dの無ディスク90秒、合成ミックス・PAD・ADPCM、起動報告と合成ディスク・保存。実ディスクとiPhoneでの動作は別途検証。'})
    (app / 'Info.plist').write_bytes(plistlib.dumps(info))
    copy_licenses(app, root, renderer_source, renderer_build)
    symbols = set(run('xcrun', 'nm', '-gUj', app / EXECUTABLE).splitlines())
    # The iPhone view reads back XFB pixels. PresentXFB is used by the Mac runner
    # and can be removed by dead stripping the iPhone executable.
    required = {'_main', '_colo_game_main', '_orre_xd_boot_retail', '_orre_xd_startup_checkpoint', '_orre_disc_reader_open',
                '_GXPC_ReadXFB', '_OBJC_CLASS_$_OrreDiscStore', '_OBJC_CLASS_$_OrreRetailDisc',
                '_OBJC_CLASS_$_OrreBootLog', '_orre_create_xd_boot_log_view', '_orre_create_colosseum_boot_view',
                '_orre_gc6e01_prepare_runtime',
                '_OBJC_CLASS_$_OrreXdTextPack', '_OBJC_CLASS_$_OrreXdTextPackStore'}
    if dual:
        required.update({'_orre_gc6e01_retail_enter', '_orre_gc6_native_colo_game_main',
                         '_orre_colosseum_functions', '_orre_gc6_native_orre_compiled_extra'})
    if not required <= symbols:
        raise RuntimeError(f'原作起動または取り込みの接続が不足しています {sorted(required - symbols)}')
    ipa = output / IPA_NAME
    if {path.name for path in app.iterdir()} != BUNDLE_FILES:
        raise RuntimeError('アプリの同梱物が予定と一致しません')
    with zipfile.ZipFile(ipa, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
        for name in sorted(BUNDLE_FILES):
            archive.write(app / name, PREFIX + name)
    executable_hash = inspect_ipa(
        ipa, colosseum_dol_entries=dual['GC6E01登録DOL関数'] if dual else None)
    report = {'成功': True, '版': VERSION, 'ビルド番号': BUILD, 'バンドルID': BUNDLE_ID,
              'ソースコミット': os.environ.get('GITHUB_SHA', ''), 'Xcode': run('xcodebuild', '-version'),
              '実機向け厳格リンク未解決数': strict['未解決シンボル数'], '原作の静的生成単位数': strict['入力単位数'],
              'Mac無ディスク試験': host, 'Mac合成ディスク試験': tests, 'Mac起動ログ試験': logs,
              '原作ROMの入力': False, '実機での原作起動': '未実施', '署名': '未署名',
              '同梱ファイル': sorted(BUNDLE_FILES), 'IPAファイル名': ipa.name,
              'IPAバイト数': ipa.stat().st_size, 'IPA SHA256': hashlib.sha256(ipa.read_bytes()).hexdigest(),
              '実行ファイルSHA256': executable_hash}
    if dual:
        from colosseum_ipa_registry import REQUIRED_ENTRIES
        report['二作品の厳格リンク'] = dual | {'未解決': 0, '重複': 0, '原作の実機起動': '未実施',
                                      'IPA内のGC6E01起動関数照合': len(REQUIRED_ENTRIES),
                                      'IPA内のGC6E01起動関数不足': 0}
    (reports / REPORT_NAME).write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'{VERSION} build {BUILD} のIPA検査に合格しました。', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check-discs', action='store_true')
    for name in ('root', 'zstd', 'renderer-source', 'renderer-build', 'output', 'colosseum-root'):
        parser.add_argument('--' + name, required=name in ('zstd', 'output'), type=lambda value: Path(value).resolve())
    args = vars(parser.parse_args())
    if args.pop('check_discs'):
        args['output'].mkdir(parents=True, exist_ok=True)
        test_mac_disc(args['output'], args['zstd'])
        run('xcrun', '--sdk', 'iphoneos', 'clang', '-arch', 'arm64', '-miphoneos-version-min=17.4',
            '-fobjc-arc', '-fsyntax-only', '-I', APP, '-I', EXPANDED, '-I', NATIVE / 'core',
            EXPANDED / 'disc_import.m', EXPANDED / 'main.m', APP / 'xd_disc_open.m', *XD_TEXT_PACK_SOURCES)
        print('ディスク取り込みと画面のiPhone SDKコンパイル検査に合格しました。', flush=True)
    else:
        if any(args[name] is None for name in ('root', 'renderer_source', 'renderer_build')):
            parser.error('IPA生成には --root、--renderer-source、--renderer-build が必要です')
        build(**args)
