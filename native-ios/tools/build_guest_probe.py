"""上流IR変換→動的データ基点への適応→静的ネイティブオブジェクトを生成。"""
import argparse
import json
from pathlib import Path
import subprocess
import sys
from rewrite_ios_ir import rewrite


def run(args):
    result = subprocess.run([str(x) for x in args], capture_output=True, text=True, errors="replace")
    if result.returncode:
        raise RuntimeError("コマンドに失敗しました:\n" + " ".join(map(str, args)) + "\n" + result.stdout + result.stderr)


def build(clang, upstream, source, output, target, symbols_path=None, includes=(), allow_dispatch=False, symbol_names=None):
    output = Path(output).absolute()
    output.parent.mkdir(parents=True, exist_ok=True)
    raw = output.with_suffix(".x32.ll")
    arm = output.with_suffix(".arm64.ll")
    ios = output.with_suffix(".ios.ll")
    symbols = output.with_suffix(".symbols.json")
    symbol_data = json.loads(Path(symbols_path).read_text(encoding="utf-8-sig")) if symbols_path else {"data": {}, "funcs": {}, "locals": {}}
    symbols.write_text(json.dumps(symbol_data), encoding="utf-8")
    run([clang, "--no-default-config", "--target=x86_64-linux-gnux32", "-ffreestanding", "-fno-builtin",
         "-fno-pic", "-fno-discard-value-names", "-fwrapv", "-fno-strict-aliasing", "-fno-delete-null-pointer-checks",
         "-O0", "-Xclang", "-disable-O0-optnone", "-S", "-emit-llvm"] +
        ["-I" + str(path) for path in includes] + [source, "-o", raw])
    run([sys.executable, "-X", "utf8", "-I", Path(upstream) / "tools/befix.py", raw, arm,
         "--unit", Path(source).stem, "--syms", symbols, "--arm64"])
    text = rewrite(arm.read_text(encoding="utf-8"), symbol_data["data"], allow_dispatch)
    if symbol_names:
        from extra_data import replace_symbols
        text = replace_symbols(text, symbol_names)
    ios.write_text(text, encoding="utf-8", newline='\n')
    run([clang, "--no-default-config", "--target=" + target, "-O2", "-ffp-contract=off", "-fno-stack-protector",
         "-Wno-override-module", "-c", ios, "-o", output])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang", required=True)
    parser.add_argument("--upstream", required=True)
    parser.add_argument("--source", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--target", default="arm64-apple-ios17.4.0")
    parser.add_argument("--symbols")
    parser.add_argument("--include", action="append", default=[])
    parser.add_argument("--allow-dispatch", action="store_true")
    args = parser.parse_args()
    build(args.clang, args.upstream, args.source, args.output, args.target, args.symbols, args.include, args.allow_dispatch)
