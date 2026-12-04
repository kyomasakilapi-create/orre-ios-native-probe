#!/usr/bin/env bash
set -euo pipefail

case "$(uname -m)" in
  arm64) arch=aarch64; sha=39f3dc5e79c22088ce878edc821dedb4ca5a1cd9f5ef915e9b3cc3053e8faefa ;;
  x86_64) arch=x86_64; sha=b0f8bdfb9035783db58dd6c19d7dea89892acc3814421853e5752fe4573e5f43 ;;
  *) exit 1 ;;
esac
bundle="zig-$arch-macos-0.14.1"
curl -fsSL "https://ziglang.org/download/0.14.1/$bundle.tar.xz" -o "$RUNNER_TEMP/zig.tar.xz"
printf '%s  %s\n' "$sha" "$RUNNER_TEMP/zig.tar.xz" | shasum -a 256 -c -
tar -xJf "$RUNNER_TEMP/zig.tar.xz" -C "$RUNNER_TEMP"
printf 'COLO_CLANG="%s" clang\nCOLO_CLANG_INC=%s\n' "$RUNNER_TEMP/$bundle/zig" "$RUNNER_TEMP/$bundle/lib/include" >> "$GITHUB_ENV"
if command -v gpatch >/dev/null; then
  mkdir "$RUNNER_TEMP/gnu-patch"
  ln -s "$(command -v gpatch)" "$RUNNER_TEMP/gnu-patch/patch"
  printf '%s\n' "$RUNNER_TEMP/gnu-patch" >> "$GITHUB_PATH"
fi
