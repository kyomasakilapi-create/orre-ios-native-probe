"""固定版の公開Cソースと間接呼出しを、変換後のWindowsコードで実行する。"""
import argparse
import json
import os
from pathlib import Path
import subprocess
from build_game_objects import build_all
from fetch_game_subset import fetch


def main(root):
    root = Path(root).absolute()
    native = root / "native-ios"
    output = root / "build/native-ios-game-subset"
    source = output / "source"
    fetch(source, root / "repos/pkmn-colosseum")
    llvm = root / "tools/windows/msys64/llvm-mingw/bin"
    mingw = root / "tools/windows/msys64/mingw64"
    clang = llvm / "clang-19.exe"
    target = "x86_64-w64-windows-gnu"
    objects = build_all(clang, root / "repos/pokemon-colosseum", source, output, target, native)
    env = dict(os.environ)
    env["PATH"] = str(mingw / "bin") + os.pathsep + str(llvm) + os.pathsep + env.get("PATH", "")
    env["GCC_EXEC_PREFIX"] = mingw.as_posix() + "/lib/gcc/"
    env["COMPILER_PATH"] = str(mingw / "bin")
    env["LIBRARY_PATH"] = str(mingw / "lib") + os.pathsep + str(mingw / "lib/gcc/x86_64-w64-mingw32/16.2.0")
    executable = output / "game_subset_runner.exe"
    command = [mingw / "bin/gcc.exe", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", "-finput-charset=UTF-8", "-fexec-charset=UTF-8",
               "-I" + str(native / "core"), native / "core/guest_window.c", native / "core/game_subset.c", native / "core/disc_header.c",
               native / "tests/game_subset_runner.c", *objects, "-o", executable]
    result = subprocess.run(list(map(str, command)), env=env, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode: raise RuntimeError(result.stdout + result.stderr)
    result = subprocess.run([str(executable)], env=env, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode: raise RuntimeError(result.stdout + result.stderr)
    report = {"結果": "Windows実行成功", "対象": "基本11項目、公開原作Cソース・データ参照・間接呼出し22項目、合成ディスクヘッダー識別12項目を2回",
              "出力": result.stdout, "原作ディスクのバイナリ一致": "未検証", "原作ゲーム全体": "未実装"}
    (root / "reports/native-ios-game-subset-result.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True)
    main(parser.parse_args().root)
