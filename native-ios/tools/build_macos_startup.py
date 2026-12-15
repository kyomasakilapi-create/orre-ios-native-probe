"""厳格リンク済みの552単位から、Macの一時ディレクトリーへ原作起動検証を生成する。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import signal
import subprocess

from build_ios_runtime import build as build_runtime


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8'))


def run(arguments, timeout=180):
    result = subprocess.run(list(map(str, arguments)), capture_output=True, text=True,
                            encoding='utf-8', errors='replace', timeout=timeout)
    if result.returncode:
        raise RuntimeError((result.stdout + result.stderr)[-3500:])
    return result.stdout


def build(root, zstd, renderer_source):
    root, zstd, renderer_source = (Path(value).resolve() for value in (root, zstd, renderer_source))
    native = Path(__file__).resolve().parents[1]
    reports = root / 'reports'
    strict = read_json(reports / 'native-ios-xd-link-metal.json')
    if strict['入力単位数'] != 552 or strict['リンク終了コード'] or strict['未解決シンボル数'] or strict['その他のエラー']:
        raise ValueError('原作552単位のiPhone向け厳格リンク成功が必要です')
    build_dir = root / 'build'
    prepared = build_dir / 'native-ios-xd-link-prepared'
    bindings = build_dir / 'native-ios-xd-bindings'
    original = build_dir / 'native-ios-xd-audit'
    port = build_dir / 'native-port-xd-pin'
    extra = build_dir / 'native-ios-xd-extra'
    mac = build_dir / 'native-macos-xd-startup'
    objects = mac / 'objects'
    objects.mkdir(parents=True, exist_ok=True)
    runtime = mac / 'runtime'
    build_runtime(native, zstd, runtime, port, original, matrix=True, rules=True, sdk_name='macosx')

    sdk = run(['xcrun', '--sdk', 'macosx', '--show-sdk-path']).strip()
    clang = run(['xcrun', '--sdk', 'macosx', '--find', 'clang']).strip()
    clangpp = run(['xcrun', '--sdk', 'macosx', '--find', 'clang++']).strip()
    target = ['-arch', 'arm64', '-isysroot', sdk, '-mmacosx-version-min=14.0']
    converter = mac / 'xd-audio-converter-check'
    run([clang, *target, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
         native / 'tests/xd_ai_apple_converter_runner.c', '-framework', 'AudioToolbox', '-o', converter])
    audio_output = json.loads(run([converter], timeout=10))
    replacements = read_json(bindings / 'manifest.json')['置換単位']
    units = read_json(prepared / 'manifest.json')['単位別']
    if len(units) != 552 or len({row['単位'] for row in units}) != 552:
        raise ValueError('原作の入力単位が重複または不足しています')

    def compile_unit(row):
        unit = row['単位']
        source = (root / replacements.get(unit, row['オブジェクト'])).with_suffix('.ll').resolve()
        if not source.is_relative_to(build_dir) or not source.is_file():
            raise ValueError('厳格リンクで使用したIRがありません: ' + unit)
        output = objects / (unit + '.o')
        run([clang, *target, '-O2', '-ffp-contract=off', '-fno-stack-protector', '-Wno-override-module',
             '-c', source, '-o', output])
        return output

    with ThreadPoolExecutor(max_workers=4) as pool:
        ordered = list(pool.map(compile_unit, units))
    include = ['-I' + str(native / 'core'), '-I' + str(native / 'renderer-check')]
    for source in (extra / 'registry.c', bindings / 'bindings.ll', bindings / 'function_registry.c',
                   native / 'renderer-check/xd_bootstrap.c'):
        obj = objects / (source.stem + '.o')
        run([clang, *target, '-O2', '-Wno-override-module', '-DORRE_XD_BOOT_SELFTEST', *include, '-c', source, '-o', obj])
        ordered.append(obj)

    metal = mac / 'metal'
    run(['cmake', '-S', native / 'renderer-check', '-B', metal, '-G', 'Ninja',
         '-DORRE_RENDERER_SOURCE=' + str(renderer_source), '-DORRE_RENDERER_BRIDGE=ON',
         '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_OSX_ARCHITECTURES=arm64',
         '-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0', '-DCMAKE_OSX_SYSROOT=' + sdk])
    run(['cmake', '--build', metal, '--target', 'sms_gx', '--parallel', '3'], timeout=600)
    renderer = Path(read_json(metal / 'renderer-targets.json')['library']).resolve()
    dependencies = sorted((metal / '_vkdeps/glslang-build').rglob('*.a'))
    required = {'libglslang.a', 'libSPIRV.a', 'libglslang-default-resource-limits.a'}
    if not renderer.is_relative_to(metal) or not required <= {path.name for path in dependencies}:
        raise ValueError('固定版のMac用Metalとシェーダー依存が揃っていません')
    app = mac / 'OrreRetailStart'
    main = objects / 'main.o'
    renderer_includes = ['-I' + str(renderer_source / directory) for directory in
                         ('ext/sms_gx/src', 'ext/sms_gx/include', 'ext/sms_gx/port_include',
                          'ext/port_headers/port_include', 'ext/dolphin_sdk/include')]
    runner_flags = [*target, '-std=c++17', '-O2', '-DORRE_XD_BOOT_SELFTEST', *include, *renderer_includes]
    run([clangpp, *runner_flags, '-fobjc-arc', '-c', native / 'renderer-check/xd_retail_runner.mm', '-o', main])
    texture = objects / 'texture.o'
    run([clangpp, *runner_flags, '-c', native / 'renderer-check/xd_texture_test.cpp', '-o', texture])
    soak = objects / 'soak.o'
    run([clangpp, *runner_flags, '-c', native / 'renderer-check/xd_soak_test.cpp', '-o', soak])
    args = [*target, '-Wl,-undefined,error', '-o', app, main, texture, soak, *ordered, '-lobjc',
            '-Wl,-force_load,' + str(runtime / 'libOrreRuntime.a'), '-Wl,-force_load,' + str(renderer), *dependencies]
    for framework in ('Metal', 'QuartzCore', 'Foundation', 'CoreFoundation', 'CoreGraphics',
                      'GameController', 'CoreHaptics', 'AudioToolbox', 'AppKit'):
        args.extend(('-framework', framework))
    response = mac / 'startup.rsp'
    response.write_text('\n'.join('"' + str(argument).replace('\\', '\\\\').replace('"', '\\"') + '"' for argument in args)
                        + '\n', encoding='utf-8')
    run([clangpp, '@' + str(response)])
    metal_wait = subprocess.run([app, '--host-metal-fifo-wait'], capture_output=True, text=True, timeout=30,
                                env={**os.environ, 'MTL_DEBUG_LAYER': '1', 'MTL_DEBUG_LAYER_ERROR_MODE': 'assert'})
    metal_wait_ready = (metal_wait.returncode == 0 and
        'Metal API Validation Enabled' in metal_wait.stdout + metal_wait.stderr and
        'ORRE_XD_START masked-breakpoint-metal-wait-with-pcm-ready' in metal_wait.stdout.splitlines())
    if not metal_wait_ready:
        print((metal_wait.stdout + metal_wait.stderr)[-3000:], flush=True)
        raise RuntimeError('Metal API Validation付きのFIFO再入・AI期限の検査が失敗しました')
    result = subprocess.run([app, '--host-check'], capture_output=True, text=True, timeout=30)
    if result.returncode and result.stderr:
        print(result.stderr[-2400:].strip(), flush=True)
    milestones = result.stdout.splitlines()
    memory_ready = 'ORRE_XD_START boot-memory-ready' in milestones
    pad_ready = 'ORRE_XD_START pad-input-ready' in milestones
    stream_ready = 'ORRE_XD_START stream-predictor-ready' in milestones
    halt_copy_ready = 'ORRE_XD_START halt-copy-ready' in milestones
    fifo_ready = 'ORRE_XD_START guest-fifo-ready' in milestones
    frame_fifo_ready = 'ORRE_XD_START frame-fifo-batch-ready' in milestones
    layer_reuse_ready = 'ORRE_XD_START layer-fifo-reuse-ready' in milestones
    worker_video_ready = 'ORRE_XD_START worker-video-ready' in milestones
    video_handoff = 'ORRE_XD_START video-handoff-ready' in milestones
    perf_sync_ready = 'ORRE_XD_START perf-sync-ready' in milestones
    material_ready = 'ORRE_XD_START material-class-ready' in milestones
    warning_ready = 'ORRE_XD_START warning-timeout-ready' in milestones
    fade_ready = 'ORRE_XD_START logo-fade-ready' in milestones
    audio_ready = 'ORRE_XD_START audio-dma-ready' in milestones
    audio_render_stall = 'ORRE_XD_AUDIO_RENDER_STALL 4s 700-900ms + 14s 200 DMA/s 32000 PCM frames/s' in milestones
    fresh_dma = 'ORRE_XD_AUDIO_FRESH_DMA completion, one injected miss and no replay' in milestones
    smooth_limit = 'ORRE_XD_AUDIO_SMOOTH_LIMIT fixed headroom and stereo envelope' in milestones
    jump_probe = 'ORRE_XD_AUDIO_JUMP_PROBE loop/stop/steal/aux and 17-point boundary capture' in milestones
    audio_mix = next((line.removeprefix('ORRE_XD_AUDIO_MIX ') for line in milestones
                      if line.startswith('ORRE_XD_AUDIO_MIX ')), None)
    color_lighting = next((line.removeprefix('GX guest color words: ') for line in milestones
                           if line.startswith('GX guest color words: BP=1 XF=1 ')), None)
    opening_lighting = next((line.removeprefix('GX opening modes: ') for line in milestones
                             if line.startswith('GX opening modes: ')), None)
    texture_objects = 'ORRE_XD_START guest-texture-ready' in milestones
    texture_vi = 'ORRE_XD_START textured-2d-fifo-metal-vi-ready' in milestones
    tap_ready = 'ORRE_XD_START warning-tap-ready' in milestones
    pixel_ready = 'ORRE_XD_START pixel-diagnostics-ready' in milestones
    texture_tev_ready = 'ORRE_XD_START texture-tev-diagnostics-ready' in milestones
    fifo_diagnostics = 'ORRE_XD_START fifo-diagnostics-preserved' in milestones
    if result.returncode == 0:
        active = subprocess.run([app, '--host-reject-fifo'], capture_output=True, text=True, timeout=15)
        disabled = subprocess.run([app, '--host-reject-fifo-disabled'], capture_output=True, text=True, timeout=15)
        renderer_fault = subprocess.run([app, '--host-reject-renderer'], capture_output=True, text=True, timeout=15)
        fifo_diagnostics = (fifo_diagnostics and active.returncode == -signal.SIGABRT
                            and 'GX診断 1/10' in active.stdout and '継続不可' in active.stdout
                            and 'gp=1' in active.stdout and disabled.returncode == -signal.SIGABRT
                            and 'GX診断' not in disabled.stdout and 'FIFO SDK境界' in disabled.stderr
                            and renderer_fault.returncode == -signal.SIGABRT
                            and 'GX診断 1/10｜GX描画部' in renderer_fault.stdout
                            and '合成の頂点形式を拒否 (7)' in renderer_fault.stdout
                            and '継続不可' in renderer_fault.stdout)
    host_ready = result.returncode == 0 and 'ORRE_XD_START headless-metal-ready' in milestones
    soak_ready = False
    soak_windows = []
    if host_ready:
        try:
            soak_run = subprocess.run([app, '--host-soak'], text=True, capture_output=True, timeout=115)
            soak_lines = soak_run.stdout.splitlines()
            soak_windows = [line.removeprefix('ORRE_XD_SOAK ') for line in soak_lines if line.startswith('ORRE_XD_SOAK ')]
            soak_ready = (soak_run.returncode == 0 and len(soak_windows) == 6 and
                          'ORRE_XD_START runtime-soak-90s-ready' in soak_lines)
            if not soak_ready and soak_run.stderr:
                print(soak_run.stderr[-2400:].strip())
        except subprocess.TimeoutExpired:
            print('Macの無ディスク90秒実行が待機上限に達しました。')
    report = {'macOS厳格リンク': True, '原作の静的生成単位数': len(units), 'Metal初期化': host_ready,
              '固定版の起動メモリー配置': memory_ready,
              '合成PAD入力': pad_ready, 'AudioConverterの32kHzから48kHzへの合成PCM変換': audio_output,
              '描画の例外ベクターコピー': halt_copy_ready,
              'XFB用FIFOの原作接続': fifo_ready, '描画FIFOの連続転送': frame_fifo_ready,
              '描画レイヤーのFIFO解放と再利用': layer_reuse_ready,
              '補助スレッドの再走査とXFBコピー': worker_video_ready,
              '映像出力とMetal画素の受け渡し': video_handoff,
              '描画計測の同期通知': perf_sync_ready,
              '材質クラスの継承初期化': material_ready,
              '警告画面の時間切れ': warning_ready, 'ロゴのフェード進行': fade_ready,
              '合成PCMの音声DMA': audio_ready, '合成MusyX混合の計測': audio_mix,
              '合成DMAの完了通知・未更新時のフェード': fresh_dma, '固定余裕とリミッター': smooth_limit,
              '合成MusyXの跳びの切り分け': jump_probe,
              'Metal API Validation付きのFIFO再入・AI期限': metal_wait_ready,
              '描画負荷4秒と停止14秒の音声DMA毎秒200回': audio_render_stall,
              'ADPCM予測値のバッファー読み取り': stream_ready,
              'FIFO診断の安全な継続と停止': fifo_diagnostics,
              'EFB・XFB・VIの画素診断': pixel_ready,
              'TEV設定とテクスチャ変換の診断': texture_tev_ready,
              '警告画面のA入力': tap_ready,
              '原作形式のテクスチャ記述子と描画': texture_objects,
              '合成照明のBP・XFとMetalの画素': color_lighting,
              '船の場面に対応する合成照明モードの検査': opening_lighting,
              '警告画面相当の自作2DリストとMetal完了・VI': texture_vi,
              '無ディスク90秒連続検証': soak_ready, '無ディスク90秒の15秒ごとの観測': soak_windows,
              'Metal検査終了コード': result.returncode, '原作起動試験': '未実施（入力ディスクなし）'}
    (reports / 'native-macos-xd-startup.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n',
                                                        encoding='utf-8')
    print(json.dumps(report, ensure_ascii=False, indent=2))
    if not memory_ready:
        raise RuntimeError('Macの原作起動メモリー配置が失敗しました')
    if not pad_ready:
        raise RuntimeError('Macの合成PAD入力検査が失敗しました')
    if not stream_ready:
        raise RuntimeError('MacのADPCM予測値読み取り検査が失敗しました')
    if result.returncode != 77:
        if not halt_copy_ready:
            raise RuntimeError('Macの例外ベクターコピー検査が失敗しました')
        if not fifo_ready or not frame_fifo_ready or not layer_reuse_ready or not worker_video_ready or not video_handoff:
            for line in milestones:
                if line.startswith('ORRE_XD_START '):
                    print(line)
            if result.stderr:
                print(result.stderr[-1400:].strip())
            raise RuntimeError('MacのXFB転送・映像出力・画素受け渡しの検査が失敗しました')
        if not perf_sync_ready:
            raise RuntimeError('Macの描画計測の同期通知検査が失敗しました')
        if not material_ready:
            raise RuntimeError('Macの材質クラス初期化検査が失敗しました')
        if not (warning_ready and fade_ready and audio_ready and audio_mix and audio_render_stall and
                fresh_dma and smooth_limit and jump_probe):
            raise RuntimeError('Macの警告画面・フェード・音声DMA・混合クリップ検査が失敗しました')
        if not (fifo_diagnostics and pixel_ready and texture_tev_ready and texture_objects and
                color_lighting and opening_lighting and texture_vi and tap_ready):
            for line in milestones:
                if line.startswith('ORRE_XD_START '):
                    print(line)
            if result.stderr:
                print(result.stderr[-2400:].strip())
            raise RuntimeError('MacのFIFO・映像・照明・警告入力の診断試験が失敗しました')
        if not host_ready:
            raise RuntimeError('MacのMetal初期化検査が失敗しました')
    if not soak_ready:
        raise RuntimeError('Macの無ディスク90秒連続検証が失敗しました')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('root', 'zstd', 'renderer-source'):
        parser.add_argument('--' + name, required=True)
    args = parser.parse_args()
    build(args.root, args.zstd, args.renderer_source)
