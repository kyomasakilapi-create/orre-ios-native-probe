"""固定版のWin64 COFF、ホストSDK、SDL2/OpenGLをProbeの実行ファイルへ厳格リンクする。"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile


NATIVE = Path(__file__).resolve().parents[1]
TARGET = "x86_64-w64-windows-gnu"
SYSTEM_LIBRARIES = ("bcrypt", "ws2_32", "winmm", "opengl32", "gdi32", "d3d11", "dxgi",
                    "ole32", "shell32", "user32", "imm32", "version", "setupapi")


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check_coff(path):
    with path.open("rb") as stream:
        header = stream.read(8)
    if len(header) != 8 or not (header[:2] == b"\x64\x86" or
                              header[:4] == b"\x00\x00\xff\xff" and header[6:8] == b"\x64\x86"):
        raise ValueError(f"Windows x64 COFFオブジェクトが必要です {path.name}")


def check_pe(path):
    with path.open("rb") as stream:
        dos = stream.read(64)
        if len(dos) != 64 or dos[:2] != b"MZ":
            raise ValueError(f"Windows PEが必要です {path.name}")
        stream.seek(struct.unpack_from("<I", dos, 60)[0])
        coff = stream.read(26)
    if len(coff) != 26 or coff[:6] != b"PE\0\0\x64\x86" or coff[24:] != b"\x0b\x02":
        raise ValueError(f"Windows x64 PEが必要です {path.name}")


def aot_objects(root):
    manifest = root / "reports/windows-xd-objects.json"
    spec = json.loads(manifest.read_bytes())
    if (spec["target"], spec["compiled_units"], spec["disc_input"]) != (TARGET, 552, False):
        raise ValueError("Windows用の固定XD原作552単位のマニフェストが必要です")
    objects = []
    for row in spec["game_objects"]:
        path = (root / row["path"]).resolve()
        if not path.is_relative_to(root) or not path.is_file() or sha256(path) != row["sha256"]:
            raise ValueError(f"Windows用の原作オブジェクトがマニフェストと一致しません {path.name}")
        check_coff(path)
        objects.append(path)
    if len(objects) != 555 or len(set(objects)) != len(objects):
        raise ValueError("原作552単位と接続・関数表・追加データのオブジェクトが必要です")
    return manifest, objects


def run(command, log):
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False, timeout=180)
    log.write_bytes(result.stdout)
    if result.returncode:
        text = result.stdout.decode("utf-8", "replace")
        undefined = set(re.findall(r"(?:undefined symbol: |undefined reference to [`'])([^'\r\n]+)", text))
        duplicates = set(re.findall(r"duplicate symbol: ([^\r\n]+)", text))
        raise RuntimeError(f"{log.stem} が終了コード {result.returncode} で失敗しました。"
                           f"未解決 {len(undefined)}、重複 {len(duplicates)}。詳細 {log}")


def link(args):
    output = args.output.resolve()
    if output.is_relative_to(NATIVE.parent):
        raise ValueError("生成先にはリポジトリ外の作業先を指定してください")
    output.mkdir(parents=True, exist_ok=True)
    manifest, originals = aot_objects(args.aot_root.resolve())
    runtime = args.runtime.resolve()
    renderer = [path.resolve() for path in args.renderer]
    import_library = (args.sdl / "lib/libSDL2.dll.a").resolve()
    sdl_dll = args.sdl / "bin/SDL2.dll"
    for archive in [runtime, *renderer, import_library]:
        if not archive.is_file():
            raise ValueError(f"Windows用ライブラリーがありません {archive.name}")
    check_pe(sdl_dll)
    include = [NATIVE / name for name in ("core", "renderer-check", "windows-host")]
    include.append((args.sdl / "include/SDL2").resolve())
    options = ["--target=" + TARGET, "-O2", "-Wall", "-Wextra", "-DORRE_RUNTIME_BUILD",
               "-DORRE_WINDOWS_RUNTIME", "-U_WIN32_WINNT", "-D_WIN32_WINNT=0x0A00",
               *(flag for path in include for flag in ("-I", path))]
    sources = (NATIVE / "windows-host/pad_script.cpp", NATIVE / "windows-host/xd_main.cpp",
               NATIVE / "renderer-check/xd_bootstrap.c", NATIVE / "renderer-check/xd_io_sdl.c")
    with tempfile.TemporaryDirectory(prefix="orre-win-link-", dir=output) as temporary:
        workspace = Path(temporary)
        local = []
        for source in sources:
            c = source.suffix == ".c"
            obj = workspace / (source.stem + ".o")
            run([args.cc if c else args.cxx, *options, "-std=c11" if c else "-std=c++17",
                 "-c", source, "-o", obj], output / (source.stem + "-compile.log"))
            check_coff(obj)
            local.append(obj)

        executable = workspace / "OrreProbeXD.exe"
        response = workspace / "original-objects.rsp"
        response.write_text("\n".join(json.dumps(path.as_posix(), ensure_ascii=False) for path in originals) + "\n",
                            encoding="utf-8")
        # LLVM-MinGW enforces unresolved symbols at the final PE link.
        run([args.cxx, "--target=" + TARGET, "-municode", "-Wl,--no-undefined", *local, "@" + str(response),
             "-Wl,--start-group", runtime, *renderer, import_library, "-Wl,--end-group",
             *("-l" + name for name in SYSTEM_LIBRARIES), "-o", executable], output / "strict-link.log")
        check_pe(executable)
        report = {
            "target": TARGET, "compiled_units": 552, "disc_input": False, "strict_link": "passed",
            "aot_manifest_sha256": sha256(manifest), "executable_sha256": sha256(executable),
            "sdl2_sha256": sha256(sdl_dll),
        }
        shutil.copyfile(sdl_dll, workspace / "SDL2.dll")
        (workspace / "result.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        for name in ("SDL2.dll", "OrreProbeXD.exe", "result.json"):
            (workspace / name).replace(output / name)
    print(json.dumps(report, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, help="LLVM-MinGW clang.exe")
    parser.add_argument("--cxx", required=True, help="LLVM-MinGW clang++.exe")
    parser.add_argument("--aot-root", type=Path, required=True, help="Windows原作AOTの作業先")
    parser.add_argument("--runtime", type=Path, required=True, help="Windowsランタイムのアーカイブ")
    parser.add_argument("--renderer", type=Path, action="append", required=True, help="Windows描画アーカイブ。必要な順で複数指定可")
    parser.add_argument("--sdl", type=Path, required=True, help="SDL2 MinGWのx86_64-w64-mingw32ディレクトリー")
    parser.add_argument("--output", type=Path, required=True, help="最終リンクのローカル出力先")
    link(parser.parse_args())


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
