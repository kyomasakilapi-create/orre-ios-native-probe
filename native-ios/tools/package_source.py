"""新規の検証コードだけを、ビルド用リポジトリへ渡せるZIPへまとめる。"""
import argparse
import hashlib
import json
import plistlib
import re
from pathlib import Path
import zipfile

FILES = ["CMakeLists.txt", ".gitignore", "LICENSE", "README_日本語.txt",
         "probes/guest_probe.c", "probes/macho_entry.c", "core/guest_window.h", "core/guest_window.c",
         "tests/probe_runner.c", "app/main.m", "app/Info.plist.in", "tools/rewrite_ios_ir.py",
         "tools/build_guest_probe.py", "tools/check_probe.py", "tools/fetch_befix.py",
         "tools/package_source.py", "ci/build-ios.yml"]
FILES += ["core/game_subset.h", "core/game_subset.c", "core/disc_header.h", "core/disc_header.c",
          "probes/bridge_probe.c", "tests/game_subset_runner.c", "tools/fetch_game_subset.py", "tools/check_game_subset.py", "tools/build_game_objects.py"]
FILES += ["tools/disc_reference.py", "tests/test_disc_reference.py", "ci/check-disc-reference.yml"]
FILES += ["core/disc_reader.h", "core/disc_reader.c", "tools/fetch_zstd.py", "tools/zstd-pins.json",
          "tools/build_disc_library.py", "tests/test_native_disc.py"]
FILES += ["tests/disc_reader_runner.c"]
FILES += ["tools/audit_xd_static.py", "tools/xd_static_tools.py", "tools/xd_pcm_source.py"]
FILES += ["tests/test_ir_adaptation.py"]
FILES += ["tools/extra_data.py", "tools/build_extra_pool.py", "tools/check_extra_image.py",
          "core/extra_image.c", "core/extra_image.h", "probes/extra_probe.c", "tests/extra_image_runner.c", "tests/test_extra_data.py"]
FILES += ["tools/audit_static_link.py"]
FILES += ["tools/build_extra_probe.py"]
FILES += ["core/guest_stack.h", "core/guest_stack.c", "core/guest_stack_arm64.S",
          "probes/variadic_probe.c", "tests/guest_stack_runner.c", "tools/check_guest_stack.py"]
FILES += ["tools/xd_symbol_refs.py"]
FILES += ["tests/test_xd_symbol_refs.py"]
FILES += ["tools/function_providers.py", "tools/prepare_static_link.py", "tests/test_function_providers.py"]
FILES += ["tools/symbol_bindings.py", "tools/build_symbol_bindings.py", "tools/xd_registry_audit.py",
          "tests/native_test_support.py", "tests/test_symbol_bindings.py"]
FILES += ["core/function_dispatch.c", "core/function_dispatch.h", "tests/function_dispatch_runner.c", "tools/check_function_dispatch.py"]
FILES += ["core/guest_access.h", "core/guest_access.c", "core/runtime_core.h", "core/runtime_core.c",
          "core/host_clock.c", "core/dvd_services.h", "core/dvd_services.c", "probes/runtime_probe.c",
          "tests/runtime_services_runner.c", "tools/check_runtime_services.py", "tools/build_ios_runtime.py"]
FILES += ["core/runtime_test.h", "tools/generate_runtime_fixture.py"]
FILES += ["core/thread_stack.h", "core/thread_stack.c", "core/native_thread.h", "core/native_thread.c",
          "core/thread_test.h", "probes/thread_probe.c", "tests/thread_stacks_runner.c", "tools/check_thread_stacks.py"]
FILES += ["core/os_threads.h", "core/os_threads.c", "core/os_threads_test.h",
          "probes/os_threads_probe.c", "tests/os_threads_runner.c", "tools/check_os_threads.py"]
FILES += ["core/os_context.h", "core/os_context.c", "core/os_alarm.h", "core/os_alarm.c",
          "core/alarm_test.h", "tests/alarms_runner.c", "tools/check_alarms.py",
          "probes/idle_probe.c", "core/idle_test.h", "tests/idle_runner.c", "tools/check_idle.py"]
FILES += ["core/full_test.h", "tests/full_probe_runner.c", "tools/check_complete_probe.py"]
FILES += ["core/video.h", "core/video.c", "core/xfb.h", "core/xfb.c", "core/video_test.h",
          "probes/video_probe.c", "tests/video_runner.c", "tools/check_video.py"]
FILES += ["app/preview.metal"]
FILES += ["core/gx_copy.h", "core/gx_copy.c", "core/gx_copy_test.h", "probes/gx_copy_probe.c", "tests/gx_copy_runner.c", "tools/check_gx_copy.py"]

FILES += ["core/gx_geometry.h", "core/gx_geometry.c", "core/gx_geometry_test.h", "probes/gx_geometry_probe.c", "tests/gx_geometry_runner.c", "tools/check_gx_geometry.py"]

FILES += ["tools/metal-renderer-pins.json", "tools/fetch_metal_renderer.py", "tools/check_metal_renderer.py", "renderer-check/CMakeLists.txt", "renderer-check/link_check.cpp", "renderer-check/host_compat.cpp", "renderer-check/bundle_compat.h", "ci/check-metal-renderer.yml"]
FILES += ["tools/adapt_metal_renderer.py", "tools/check_renderer_bridge.py", "renderer-check/renderer_namespace.h",
          "renderer-check/guest_bridge.h", "renderer-check/guest_bridge.cpp", "renderer-check/xd_gx_matrices.cpp", "renderer-check/renderer_view.h",
          "renderer-check/renderer_view.mm", "renderer-check/bridge_runner.cpp"]
FILES += ["renderer-check/synthetic_scene.h", "renderer-check/synthetic_scene.cpp", "renderer-check/gpu_runner.mm", "tools/renderer_pixels.py"]
FILES += ["renderer-check/gpu_probe.h", "renderer-check/gpu_probe.mm", "app/Info-renderer.plist.in", "tools/build_device_probe.py", "ci/build-device.yml"]
FILES += ["tools/publish_device_build.py", "ci/delivery-known-hosts.txt"]
FILES += ["tools/gx-abi-pins.json", "tools/prepare_gx_abi.py", "renderer-check/gx_abi_compat.h",
          "renderer-check/gx_abi_bridge.cpp", "renderer-check/gx_abi_runner.cpp", "probes/gx_abi_probe.c"]
FILES += ["tools/game-matrix-pins.json", "tools/prepare_game_gx.py", "probes/game_gx_probe.c", "renderer-check/game_gx_probe.h",
          "renderer-check/game_gx_probe.mm", "renderer-check/game_gx_bridge.cpp", "renderer-check/game_gx_runner.mm"]
FILES += ["app/Info-game-gx.plist.in"]
FILES += ["renderer-check/game_gx_core.cpp"]
FILES += ["renderer-check/renderer_cleanup.inc", "renderer-check/xd_render_diagnostics.h",
          "renderer-check/xd_render_diagnostics.inc", "renderer-check/xd_texture_objects.inc",
          "renderer-check/xd_color_abi.inc"]
FILES += ["renderer-check/xd_fifo.h", "renderer-check/xd_fifo.cpp", "renderer-check/fifo_runner.mm", "renderer-check/fifo_test.cpp", "probes/fifo_callback_probe.c"]
FILES += ["tools/audit_fifo_calls.py"]
FILES += ["renderer-check/xd_fifo_sdk.h", "renderer-check/xd_fifo_sdk.cpp", "renderer-check/fifo_sdk_test.cpp",
          "probes/fifo_sdk_probe.c", "tools/prepare_fifo_sdk.py"]
FILES += ["renderer-check/fifo_probe.h", "renderer-check/fifo_device.cpp", "app/Info-fifo.plist.in"]
FILES += ["renderer-check/fifo_sdk_events.cpp"]

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True)
    parser.add_argument("--label", help="アプリの版とは別の検証ツール用ラベル。例：stage16-tools")
    args = parser.parse_args()
    root = Path(args.root).absolute()
    native = root / "native-ios"
    version = plistlib.loads((native / "app/Info.plist.in").read_bytes())["CFBundleShortVersionString"]
    label = args.label or version
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.-]{0,60}", label):
        raise ValueError("ソースパッケージのラベルが不正です")
    package = root / ("downloads/native-ios/OrreNativeProbe-source-" + label + ".zip")
    package.parent.mkdir(parents=True, exist_ok=True)
    # 過去の検証済みパッケージを新しいツールで上書きしない。
    with zipfile.ZipFile(package, "x", compression=zipfile.ZIP_DEFLATED) as archive:
        for name in FILES: archive.write(native / name, "native-ios/" + name)
        archive.write(native / "ci/build-ios.yml", ".github/workflows/build-ios.yml")
        archive.write(native / "ci/check-disc-reference.yml", ".github/workflows/check-disc-reference.yml")
        archive.write(native / "ci/check-metal-renderer.yml", ".github/workflows/check-metal-renderer.yml")
        archive.write(native / "ci/build-device.yml", ".github/workflows/build-device.yml")
        archive.write(root / "scripts/build-native-ios-macos.sh", "scripts/build-native-ios-macos.sh")
        archive.writestr("README_日本語.txt", "新規の技術検証コードです。native-ios/README_日本語.txtを参照してください。\nROM・SDK・署名情報は含みません。\n")
    with zipfile.ZipFile(package) as archive:
        if archive.testzip() is not None: raise RuntimeError("ZIPのCRC検証に失敗しました")
        if any(name.lower().endswith((".rvz", ".iso", ".mobiledevicepairing", ".p12", ".mobileprovision")) for name in archive.namelist()):
            raise RuntimeError("パッケージへ含めないファイルが見つかりました")
    metadata = {"相対パス": str(package.relative_to(root)), "バイト数": package.stat().st_size,
                "SHA256": hashlib.sha256(package.read_bytes()).hexdigest(), "許可一覧ソース数": len(FILES),
                "ZIP項目数": len(FILES) + 6}
    status_path = root / "reports/native-ios-stage1-status.json"
    status = json.loads(status_path.read_text(encoding="utf-8-sig")) if status_path.exists() else {}
    status["検証ツールソースパッケージ" if args.label else "ソースパッケージ"] = metadata
    status_path.write_text(json.dumps(status, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(metadata, ensure_ascii=False, indent=2))
