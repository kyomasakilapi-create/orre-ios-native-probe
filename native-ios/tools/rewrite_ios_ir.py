"""固定版befixのARM64出力を、検証範囲内でiOSの静的オブジェクトへ渡す。

初期段階は、32bitのゲストアドレス・メモリーアクセスを持つ関数に限定する。
データ再配置やコンストラクターを黙って無視しない。未対応入力は停止する。
上流の固定アドレス1TiBを、実行時に確保する4GiB境界のデータ領域へ置き換える。
CPUの実行コードは生成・コピーせず、ビルド時にMach-Oへコンパイルする。
"""
import re

FIXED_BASE = 1 << 40
IOS_TRIPLE = "arm64-apple-ios17.4.0"
IOS_LAYOUT = "e-m:o-i64:64-i128:128-n32:64-S128-Fn32"


def rewrite(text):
    if "@orre_guest_base" in text:
        raise ValueError("入力に予約済みシンボルorre_guest_baseが存在します")
    for token in ('section "colo_fixups"', 'section "colo_ctors"', '@llvm.global_ctors',
                  'thread_local', 'blockaddress(', 'llvm.va_start', '@colo_fn('):
        if token in text:
            raise ValueError("この検証では未対応の再配置または初期化です: " + token)
    if re.search(r'^@(?!llvm\.)', text, re.M):
        raise ValueError("ゲームのグローバルデータ配置は、この関数単位の検証では未対応です")
    out = []
    inside = False
    counter = 0

    def fresh():
        nonlocal counter
        counter += 1
        return "%orre.ios." + str(counter)

    def base_load(prefix):
        name = fresh()
        prefix.append("  " + name + " = load i64, ptr @orre_guest_base, align 8")
        return name

    constant = re.compile(r"inttoptr \(i64 (\d+) to ptr\)")
    for line in text.splitlines():
        if line.startswith("target triple"):
            out.append('target triple = "' + IOS_TRIPLE + '"')
            continue
        if line.startswith("target datalayout"):
            out.append('target datalayout = "' + IOS_LAYOUT + '"')
            continue
        if line.startswith("define "):
            inside = True
        prefix = []
        if inside:
            # 元のOR演算は4GiB境界を前提とする。確保先も同じ境界に制限する。
            match = re.search(r"\bor i64 (.+), " + str(FIXED_BASE) + r"$", line)
            if match:
                line = line[:match.start()] + "add i64 " + match[1] + ", " + base_load(prefix)

            def replace_constant(match):
                value = int(match[1])
                if not FIXED_BASE <= value < FIXED_BASE + (1 << 32):
                    raise ValueError("未対応の絶対ポインター定数: " + str(value))
                base = base_load(prefix)
                address, pointer = fresh(), fresh()
                prefix.extend(["  " + address + " = add i64 " + base + ", " + str(value - FIXED_BASE),
                               "  " + pointer + " = inttoptr i64 " + address + " to ptr"])
                return pointer

            line = constant.sub(replace_constant, line)
        elif str(FIXED_BASE) in line or constant.search(line):
            raise ValueError("グローバル初期値内のゲストポインター再配置は未実装です")
        out.extend(prefix)
        out.append(line)
        if line == "}":
            inside = False
    out.append("@orre_guest_base = external global i64, align 8")
    result = "\n".join(out) + "\n"
    if str(FIXED_BASE) in result:
        raise ValueError("固定1TiBアドレスが残っています")
    return result
