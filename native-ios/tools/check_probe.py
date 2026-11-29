"""Windowsで変換関数を実行し、iOS用Mach-Oの静的リンク構造も確認する。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
from build_guest_probe import build
from rewrite_ios_ir import rewrite, FIXED_BASE


def run(args, env):
    result = subprocess.run([str(a) for a in args], env=env, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode:
        raise RuntimeError(" ".join(map(str, args)) + "\n" + result.stdout + result.stderr)
    return result.stdout.strip()


def inspect_macho(path, executable):
    data = Path(path).read_bytes()
    magic, cpu, subtype, kind, commands, size, flags, reserved = struct.unpack_from("<8I", data)
    if magic != 0xFEEDFACF or cpu != 0x0100000C or kind != (2 if executable else 1):
        raise AssertionError("期待したARM64 Mach-Oではありません")
    offset, platform, signature, symbols = 32, None, False, set()
    writable_code = False
    for _ in range(commands):
        command, length = struct.unpack_from("<II", data, offset)
        if length < 8 or offset + length > len(data): raise AssertionError("壊れたロードコマンドです")
        if command == 0x32:
            platform = struct.unpack_from("<I", data, offset + 8)[0]
        elif command == 0x1D:
            signature = True
        elif command == 0x19:
            initial = struct.unpack_from("<I", data, offset + 60)[0]
            writable_code |= (initial & 6) == 6
        elif command == 2:
            symoff, count, stroff, strsize = struct.unpack_from("<4I", data, offset + 8)
            strings = data[stroff:stroff + strsize]
            for index in range(count):
                name, typ, section, desc, value = struct.unpack_from("<IBBHQ", data, symoff + 16 * index)
                symbols.add(strings[name:].split(b"\0", 1)[0].decode("utf-8"))
        offset += length
    if platform != 2: raise AssertionError("iOSプラットフォーム指定がありません")
    # 再配置可能オブジェクトの保護属性は配置前の値。実行形式の属性だけを判定する。
    if executable and writable_code: raise AssertionError("書込可能かつ実行可能なセグメントがあります")
    for name in ("_orre_probe_add", "_orre_probe_fixed_read", "_orre_guest_base"):
        if name not in symbols: raise AssertionError("必要な静的シンボルがありません: " + name)
    return {"形式": "ARM64 Mach-O実行形式" if executable else "ARM64 Mach-Oオブジェクト",
            "プラットフォーム": "iOS", "書込実行の兼用セグメント": writable_code if executable else "リンク前のため判定対象外",
            "アドホック署名領域": signature,
            "注意": "Apple開発用署名ではなく、iPhoneで実行確認したものでもない",
            "バイト数": len(data), "SHA256": hashlib.sha256(data).hexdigest()}


def main(root):
    root = Path(root).absolute()
    native = root / "native-ios"
    output = root / "build/native-ios-probe"
    output.mkdir(parents=True, exist_ok=True)
    llvm = root / "tools/windows/msys64/llvm-mingw/bin"
    mingw = root / "tools/windows/msys64/mingw64"
    clang = llvm / "clang-19.exe"
    env = dict(os.environ)
    env["PATH"] = str(mingw / "bin") + os.pathsep + str(llvm) + os.pathsep + env.get("PATH", "")
    env["GCC_EXEC_PREFIX"] = mingw.as_posix() + "/lib/gcc/"
    env["COMPILER_PATH"] = str(mingw / "bin")
    env["LIBRARY_PATH"] = str(mingw / "lib") + os.pathsep + str(mingw / "lib/gcc/x86_64-w64-mingw32/16.2.0")
    upstream = root / "repos/pokemon-colosseum"
    source = native / "probes/guest_probe.c"
    macho = output / "guest_macho.o"
    build(clang, upstream, source, macho, "arm64-apple-ios17.4.0")
    windows = output / "guest_windows.o"
    build(clang, upstream, source, windows, "x86_64-w64-windows-gnu")
    executable = output / "probe_runner.exe"
    run([mingw / "bin/gcc.exe", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-finput-charset=UTF-8", "-fexec-charset=UTF-8",
         "-I" + str(native / "core"), native / "core/guest_window.c", native / "tests/probe_runner.c",
         windows, "-o", executable], env)
    execution = run([executable], env)
    entry = output / "macho_entry.o"
    run([clang, "--no-default-config", "--target=arm64-apple-ios17.4.0", "-ffreestanding", "-c",
         native / "probes/macho_entry.c", "-o", entry], env)
    linked = output / "probe_ios_macho"
    run([llvm / "ld.lld.exe", "-flavor", "darwin", "-arch", "arm64", "-platform_version", "ios", "17.4", "27.2",
         "-e", "_orre_probe_entry", "-adhoc_codesign", macho, entry, "-o", linked], env)
    rejected = []
    for token in ('section "colo_fixups"', 'section "colo_ctors"', 'llvm.va_start', '@colo_fn(', '@game_data = global i32 1'):
        try: rewrite(token)
        except ValueError: rejected.append(token)
        else: raise AssertionError("未対応入力を拒否できませんでした: " + token)
    report = {"段階": "ゲーム素材を含まない静的変換の技術検証", "Windows上の実行結果": execution,
              "Windows実行試験": "成功（11項目を確保・解放を挟んで2回実行）",
              "Mach-Oオブジェクト": inspect_macho(macho, False),
              "Mach-O静的リンク": inspect_macho(linked, True),
              "未対応入力の拒否試験": {"成功数": len(rejected), "対象": rejected},
              "上流変換器SHA256": hashlib.sha256((upstream / "tools/befix.py").read_bytes()).hexdigest(),
              "このWindows検証の対象外": ["iPhone上でのデータ領域確保・実行", "UIKit/MetalアプリのMacビルドと実機署名の判定", "原作の関数・全ゲームの統合"]}
    report_path = root / "reports/native-ios-probe-result.json"
    report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True)
    main(parser.parse_args().root)
