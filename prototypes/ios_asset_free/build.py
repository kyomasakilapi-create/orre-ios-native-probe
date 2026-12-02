"""Build a self-authored, unsigned iOS fixture with pinned MIT runtime files.

No network, signing, deployment, ROM access, or upstream downloads are performed.
The output directory must be new and outside both source trees.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import platform
import plistlib
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCE_ROOT = HERE.parents[1]
EXECUTABLE = "OrreAssetFreeProbe"
VERSION = "0.1.0"
BUNDLE_ID = "dev.orre.assetfreeprobe"
APP_FILES = {"Info.plist", EXECUTABLE, "probe.metallib", "Probe-MIT-LICENSE.txt"}


def verify_app_info(info: dict) -> None:
    if info.get("CFBundleIdentifier") != BUNDLE_ID or info.get("CFBundleShortVersionString") != VERSION:
        raise RuntimeError("Unexpected app identifier or version")
    # SideSign prefers CFBundleDisplayName when registering Apple's appIdName.
    # This probe uses one fixed ASCII name; Japanese UIKit text is unaffected.
    for key in ("CFBundleDisplayName", "CFBundleName", "CFBundleExecutable"):
        if info.get(key) != EXECUTABLE:
            raise RuntimeError(f"SideStore registration requires {key}={EXECUTABLE}")


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify_sources(probe_root: Path) -> tuple[dict, dict[str, Path]]:
    pins = json.loads((HERE / "pins.json").read_text(encoding="utf-8"))
    source_files = {}
    for name, digest in pins["files"].items():
        path = (probe_root / name).resolve()
        if not path.is_relative_to(probe_root) or not path.is_file():
            raise RuntimeError(f"Missing pinned source inside probe root: {name}")
        if path.stat().st_size > 1024 * 1024:
            raise RuntimeError(f"Pinned source is unexpectedly large: {name}")
        # Only these pinned text sources are normalized. Git's Windows checkout may
        # use CRLF; a macOS checkout of the same Git blob uses LF.
        normalized_digest = hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n")).hexdigest()
        if normalized_digest != digest:
            raise RuntimeError(f"Pinned source hash mismatch: {name}")
        source_files[name] = path
    return pins, source_files


def inspect_macho(path: Path) -> dict:
    data = path.read_bytes()
    if len(data) < 32 or struct.unpack_from("<IIII", data) != (0xFEEDFACF, 0x100000C, 0, 2):
        raise RuntimeError("Expected a thin arm64 Mach-O executable")
    count, size = struct.unpack_from("<II", data, 16)
    end, at = 32 + size, 32
    if count > 1024 or end > len(data):
        raise RuntimeError("Invalid Mach-O load-command bounds")
    segments, ios = [], False
    for _ in range(count):
        if at + 8 > end:
            raise RuntimeError("Truncated Mach-O load command")
        command, length = struct.unpack_from("<II", data, at)
        if length < 8 or at + length > end:
            raise RuntimeError("Invalid Mach-O load-command length")
        if command == 0x1D:
            raise RuntimeError("Expected unsigned executable; a code signature is present")
        if command == 0x19:
            if length < 72:
                raise RuntimeError("Truncated LC_SEGMENT_64")
            name = data[at + 8:at + 24].split(b"\0", 1)[0].decode("ascii")
            maximum, initial = struct.unpack_from("<ii", data, at + 56)
            if initial & 2 and initial & 4:
                raise RuntimeError(f"Writable/executable segment rejected: {name}")
            segments.append({"name": name, "max_protection": maximum, "initial_protection": initial})
        if command == 0x32 and length >= 24:
            ios = struct.unpack_from("<I", data, at + 8)[0] == 2
        at += length
    if at != end or not ios:
        raise RuntimeError("Mach-O is not a validated iPhoneOS executable")
    return {"architecture": "arm64", "platform": "iPhoneOS", "code_signature": "absent", "writable_executable_segments": False, "segments": segments}


def verify_zstd(root: Path) -> list[Path]:
    lock = json.loads((HERE / "pins.json").read_text(encoding="utf-8"))["zstd"]
    for name, digest in lock["files"].items():
        path = (root / name).resolve()
        if not path.is_relative_to(root) or not path.is_file() or hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n")).hexdigest() != digest:
            raise RuntimeError("Zstandard source pin mismatch: " + name)
    return [root/name for name in lock["files"] if name.endswith(".c")]


def build(probe_root: Path, output: Path, build_number: int, zstd_root: Path | None = None) -> None:
    pins, files = verify_sources(probe_root)
    if zstd_root is None:
        raise RuntimeError("Pinned external Zstandard source is required (--zstd-root)")
    zstd_sources = verify_zstd(zstd_root)
    info = plistlib.loads((HERE / "Info.plist").read_bytes())
    verify_app_info(info)
    if sys.platform != "darwin":
        raise RuntimeError("macOS and an installed Xcode iPhoneOS SDK are required; use --check-only on Windows")
    if output.exists() or output.is_relative_to(SOURCE_ROOT) or output.is_relative_to(probe_root):
        raise RuntimeError("Output must be a new directory outside both source trees")
    output.mkdir(parents=True, exist_ok=False)
    logs = output / "build.log"
    stages = []

    def run(command: list[str], timeout: int = 180) -> str:
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", timeout=timeout)
        with logs.open("a", encoding="utf-8") as handle:
            handle.write("$ " + " ".join(command) + "\n" + result.stdout + "\n")
        stages.append({"tool": command[0], "exit_code": result.returncode})
        if result.returncode:
            print(result.stdout[-8000:], file=sys.stderr)
            raise RuntimeError(f"Tool failed: {command[0]} (see {logs})")
        return result.stdout.strip()

    sdk = run(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"])
    sdk_version = run(["xcrun", "--sdk", "iphoneos", "--show-sdk-version"])
    xcode = run(["xcodebuild", "-version"])
    work = output / "objects"
    work.mkdir()
    native_check = work / "runtime-host-check"
    run(["xcrun", "clang", "-std=c11", "-O2", "-Wall", "-Wextra", "-DORRE_RUNTIME_BUILD=1", "-DORRE_FIXTURE_MAIN=1",
         "-I", str(probe_root / "native-ios/core"), "-I", str(HERE), *[str(files[name]) for name in pins["compile_c_files"] if not Path(name).name.startswith("disc_")], str(HERE / "runtime_check.c"), "-o", str(native_check)])
    native_result = run([str(native_check)])
    if not native_result.startswith("PASS:"):
        raise RuntimeError("Native Mac runtime fixture did not return PASS")
    pack_check = work / "pack-host-check"
    run(["xcrun", "clang", "-fobjc-arc", "-Wall", "-Wextra", "-DORRE_PACK_SELFTEST=1",
         str(HERE / "main.m"), "-framework", "Foundation", "-framework", "CoreFoundation", "-o", str(pack_check)])
    pack_result = run([str(pack_check)])
    if not pack_result.startswith("PASS: native pack"):
        raise RuntimeError("Native Mac JSON pack fixture did not return PASS")
    print(pack_result)
    disc_check = work / "disc-store-check"
    fixture_dir = work / "disc-fixture"
    fixture_dir.mkdir()
    fixture = bytearray(0x4000)
    fixture[:6] = b"GC6E01"
    struct.pack_into(">I", fixture, 0x1c, 0xc2339f3d)
    struct.pack_into(">4I", fixture, 0x420, 0x1000, 0x2000, 12, 12)
    struct.pack_into(">I", fixture, 0x1000, 0x100)
    struct.pack_into(">I", fixture, 0x1048, 0x80003100)
    struct.pack_into(">I", fixture, 0x1090, 4)
    struct.pack_into(">I", fixture, 0x10e0, 0x80003100)
    struct.pack_into(">3I", fixture, 0x2000, 0x01000000, 0, 1)
    (fixture_dir/"dummy.iso").write_bytes(fixture)
    host_disc = [str(files["native-ios/core/disc_reader.c"]), str(HERE/"disc_policy.c"), *map(str,zstd_sources)]
    run(["xcrun", "clang", "-fobjc-arc", "-DORRE_DISC_IMPORT_SELFTEST=1", "-DZSTD_DISABLE_ASM", "-DZSTD_LEGACY_SUPPORT=0",
         "-Wno-deprecated-declarations", "-I", str(probe_root/"native-ios/core"), "-I", str(zstd_root/"lib"), "-I",str(HERE),
         str(HERE/"disc_import_test.m"), *host_disc, "-framework", "Foundation", "-o",str(disc_check)])
    disc_result = run([str(disc_check), str(fixture_dir/"dummy.iso")])
    if not disc_result.startswith("PASS:"):
        raise RuntimeError("Disc import transaction tests failed")
    app = output / "Payload" / f"{EXECUTABLE}.app"
    app.mkdir(parents=True)
    common = ["-arch", "arm64", "-isysroot", sdk, "-miphoneos-version-min=17.4", "-O2", "-Wall", "-Wextra", "-Wno-deprecated-declarations", "-DORRE_RUNTIME_BUILD=1", "-DZSTD_DISABLE_ASM", "-DZSTD_LEGACY_SUPPORT=0", "-I", str(zstd_root/"lib"), "-I", str(probe_root / "native-ios/core")]
    objects = []
    for name in pins["compile_c_files"]:
        obj = work / (Path(name).stem + ".o")
        run(["xcrun", "--sdk", "iphoneos", "clang", *common, "-std=c11", "-c", str(files[name]), "-o", str(obj)])
        objects.append(str(obj))
    for index, source in enumerate([*zstd_sources, HERE/"disc_policy.c"]):
        obj=work/f"disc-{index}.o"
        run(["xcrun","--sdk","iphoneos","clang",*common,"-std=c11","-c",str(source),"-o",str(obj)])
        objects.append(str(obj))
    run(["xcrun", "--sdk", "iphoneos", "metal", "-std=ios-metal2.3", "-mios-version-min=17.4", "-c", str(HERE / "preview.metal"), "-o", str(work / "probe.air")])
    run(["xcrun", "--sdk", "iphoneos", "metallib", str(work / "probe.air"), "-o", str(app / "probe.metallib")])
    runtime_object = work / "runtime_check.o"
    run(["xcrun", "--sdk", "iphoneos", "clang", *common, "-std=c11", "-c", str(HERE / "runtime_check.c"), "-o", str(runtime_object)])
    run(["xcrun", "--sdk", "iphoneos", "clang", *common, "-std=gnu11", "-fobjc-arc", str(HERE / "main.m"), str(HERE/"disc_import.m"), *objects, str(runtime_object),
         "-framework", "UIKit", "-framework", "Foundation", "-framework", "CoreGraphics", "-framework", "Metal", "-framework", "MetalKit", "-framework", "UniformTypeIdentifiers", "-framework", "AVFoundation",
         "-Wl,-undefined,error", "-Wl,-no_adhoc_codesign", "-o", str(app / EXECUTABLE)])
    info["CFBundleVersion"] = str(build_number)
    info["CFBundleSupportedPlatforms"] = ["iPhoneOS"]
    info["MinimumOSVersion"] = "17.4"
    info["DTPlatformName"] = "iphoneos"
    info["DTSDKName"] = "iphoneos" + sdk_version
    notice = files["native-ios/LICENSE"].read_text(encoding="utf-8")
    info["OrreThirdPartyLicense"] = notice
    info["OrreRuntimeSourceCommit"] = pins["source_commit"]
    (app / "Info.plist").write_bytes(plistlib.dumps(info, fmt=plistlib.FMT_XML))
    shutil.copyfile(files["native-ios/LICENSE"], app / "Probe-MIT-LICENSE.txt")
    with (app/"Probe-MIT-LICENSE.txt").open("a",encoding="utf-8") as notice_file:
        notice_file.write("\nZstandard (external pinned dependency):\n"+(zstd_root/"LICENSE").read_text(encoding="utf-8"))
    macho = inspect_macho(app / EXECUTABLE)
    imports = run(["xcrun", "nm", "-uj", str(app / EXECUTABLE)]).splitlines()
    forbidden = {"_dlopen", "_ptrace", "_task_for_pid", "_pthread_jit_write_protect_np", "_mmap", "_socket", "_connect"}
    if forbidden.intersection(imports):
        raise RuntimeError("Unexpected dynamic-code or network import: " + ", ".join(sorted(forbidden.intersection(imports))))
    if {path.name for path in app.iterdir()} != APP_FILES:
        raise RuntimeError("Unexpected app resource")
    ipa = output / f"{EXECUTABLE}-{VERSION}-{build_number}-unsigned.ipa"
    with zipfile.ZipFile(ipa, "x", compression=zipfile.ZIP_DEFLATED) as archive:
        for path in sorted(app.iterdir()):
            archive.write(path, path.relative_to(output).as_posix())
    with zipfile.ZipFile(ipa) as archive:
        expected = {f"Payload/{EXECUTABLE}.app/{name}" for name in APP_FILES}
        if archive.testzip() is not None or set(archive.namelist()) != expected or len(archive.namelist()) != len(expected):
            raise RuntimeError("IPA contents or CRC validation failed")
    pack = {"schema_version": 1, "pack_id": "fixture.asset-free", "pack_version": 2, "label": "自作パック導入テスト", "cube_color": [0.3, 0.8, 1.0, 1.0], "rotation_speed": 1.2}
    (output / "self-authored-pack.json").write_text(json.dumps(pack, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    report = {"schema_version": 1, "status": "PASS", "scope": "unsigned self-authored app compilation and IPA inspection only", "bundle_id": BUNDLE_ID, "version": VERSION, "build_number": build_number,
              "source_commit": pins["source_commit"], "source_hashes": pins["files"], "app_source_hashes": {name: sha256(HERE / name) for name in ("main.m", "preview.metal", "runtime_check.c", "runtime_check.h", "Info.plist", "build.py", "pins.json", "disc_import.m", "disc_import.h", "disc_policy.c", "disc_policy.h", "disc_import_test.m")},
              "xcode": xcode, "sdk_version": sdk_version, "build_host": platform.machine(), "macho": macho, "ipa_filename": ipa.name, "ipa_bytes": ipa.stat().st_size, "ipa_sha256": sha256(ipa),
              "bundle_files": {name: sha256(app / name) for name in sorted(APP_FILES)}, "mac_runtime_selftest": native_result, "mac_disc_import_selftest": disc_result, "mac_pack_selftest": pack_result, "runtime_selftest": "NOT_RUN on device", "signing": "NOT_RUN", "installation": "NOT_RUN", "launch": "NOT_RUN", "touch": "NOT_RUN", "metal_rendering": "NOT_RUN", "japanese_ui": "NOT_RUN", "audio": "NOT_RUN", "pack_import": "NOT_RUN", "save_restore": "NOT_RUN", "offline": "NOT_RUN", "update_save_retention": "NOT_RUN", "stages": stages}
    (output / "build-report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"status": "PASS", "ipa": str(ipa), "sha256": report["ipa_sha256"], "report": str(output / "build-report.json")}, ensure_ascii=False))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe-root", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--build-number", type=int, default=4)
    parser.add_argument("--zstd-root", type=Path)
    parser.add_argument("--check-only", action="store_true")
    args = parser.parse_args()
    probe_root = args.probe_root.resolve()
    pins, _ = verify_sources(probe_root)
    verify_app_info(plistlib.loads((HERE / "Info.plist").read_bytes()))
    if args.check_only:
        print(json.dumps({"status": "PASS", "scope": "pinned dependencies and app registration metadata only; not a build", "files_checked": len(pins["files"]), "source_commit": pins["source_commit"]}))
        return 0
    if not args.output or not 1 <= args.build_number <= 2147483647:
        parser.error("--output and a positive build number are required")
    build(probe_root, args.output.resolve(), args.build_number, args.zstd_root.resolve() if args.zstd_root else None)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        print(f"BUILD FAILED: {error}", file=sys.stderr)
        raise SystemExit(1)
