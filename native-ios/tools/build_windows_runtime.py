"""Build the asset-free Win64 XD host SDK and real file-backed memory card archive."""
import argparse
from pathlib import Path

from build_ios_runtime import build


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    compiler = parser.add_mutually_exclusive_group(required=True)
    compiler.add_argument("--zig", help="Zig 0.14.1 executable")
    compiler.add_argument("--clang", help="LLVM-MinGW clang executable")
    parser.add_argument("--clangxx", help="LLVM-MinGW clang++ executable")
    parser.add_argument("--ar", help="LLVM-MinGW llvm-ar executable")
    parser.add_argument("--native", default=Path(__file__).resolve().parents[1], type=Path)
    parser.add_argument("--zstd", required=True, type=Path)
    parser.add_argument("--port", required=True, type=Path, help="pinned port source checkout")
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--gameplay-audit", type=Path, help="directory containing 552 generated Windows IR units")
    parser.add_argument("--renderer-ir", nargs=3, type=Path, default=(),
                        help="Win64 xd_fifo_sdk.ll, host_compat.ll and xd_perf.ll")
    args = parser.parse_args()
    if args.zig:
        if args.clangxx or args.ar:
            parser.error("--clangxx and --ar apply only to --clang")
        target = ("-target", "x86_64-windows-gnu")
        tools = ([args.zig, "cc", *target], [args.zig, "c++", *target], [args.zig, "ar"])
    else:
        if not args.clangxx or not args.ar:
            parser.error("--clang requires --clangxx and --ar")
        target = "--target=x86_64-w64-windows-gnu"
        tools = ([args.clang, target], [args.clangxx, target], [args.ar])
    build(args.native, args.zstd, args.output, args.port, args.gameplay_audit,
          matrix=True, rules=True, windows_tools=tools, renderer_ir=args.renderer_ir)


if __name__ == "__main__":
    main()
