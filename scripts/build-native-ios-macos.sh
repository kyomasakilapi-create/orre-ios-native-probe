#!/bin/sh
# ネイティブ移植の初期検証アプリ。既存DolphiniOSのビルドとは別。
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if [ "$(uname -s)" != Darwin ]; then
  echo 'このアプリのビルドにはMacとXcodeのiOS SDKが必要です。' >&2
  exit 1
fi
OUT=${ORRE_IOS_BUILD_DIR:-"$ROOT/build/native-ios-xcode"}
python3 "$ROOT/native-ios/tools/fetch_game_subset.py" --output "$ROOT/build/native-ios-game-subset/source"
python3 "$ROOT/native-ios/tools/fetch_zstd.py" --output "$ROOT/build/native-ios-zstd/source"
if [ -n "${ORRE_CLANG:-}" ]; then
  CLANG=$ORRE_CLANG
elif [ -x /opt/homebrew/opt/llvm@19/bin/clang ]; then
  CLANG=/opt/homebrew/opt/llvm@19/bin/clang
else
  CLANG=$(xcrun --find clang)
fi
cmake -S "$ROOT/native-ios" -B "$OUT" -G Xcode \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=17.4 \
  -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO -DORRE_CLANG="$CLANG"
cmake --build "$OUT" --config Release
echo '未署名アプリのビルド完了。ゲーム本体の移植・実機動作完了を意味するものではありません。'
