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


def rewrite(text, data_symbols=None, allow_dispatch=False):
    data_symbols = data_symbols or {}
    for name, address in data_symbols.items():
        if not isinstance(address, int) or not 0x80000000 <= address < 0x81800000:
            raise ValueError("未対応のデータ配置です: " + name)
    if "@orre_guest_base" in text:
        raise ValueError("入力に予約済みシンボルorre_guest_baseが存在します")
    for token in ('section "colo_fixups"', 'section "colo_ctors"', '@llvm.global_ctors',
                  'thread_local', 'blockaddress(', 'llvm.va_start'):
        if token in text:
            raise ValueError("この検証では未対応の再配置または初期化です: " + token)
    if '@colo_fn(' in text and not allow_dispatch:
        raise ValueError("関数テーブルの登録を必要とする間接呼び出しは未許可です")
    names = r'(?:[-a-zA-Z$._][-a-zA-Z$._0-9]*|"[^"\n]+")'
    for line in text.splitlines():
        if not line.startswith('@') or line.startswith('@llvm.'): continue
        match = re.match(r'^@(' + names + r') = external (?:dso_local )?global ', line)
        if not match or match[1].strip('"') not in data_symbols:
            raise ValueError("配置が未登録のグローバルデータです: " + line[:100])
    out = []
    inside = False
    counter = 0
    function_start = 0
    function_prefix = []

    def fresh():
        nonlocal counter
        counter += 1
        return "%orre.ios." + str(counter)

    def base_load(prefix):
        name = fresh()
        prefix.append("  " + name + " = load i64, ptr @orre_guest_base, align 8")
        return name

    constant = re.compile(r"inttoptr \(i64 (\d+) to ptr\)")
    guest_word_constant = re.compile(r"ptrtoint \(ptr inttoptr \(i64 (\d+) to ptr\) to i32\)")
    symbol_pattern = (re.compile(r'@(' + '|'.join(re.escape(name) for name in sorted(data_symbols, key=len, reverse=True)) + r')(?![-\w.$])')
                      if data_symbols else None)
    for line in text.splitlines():
        if re.match(r'^\$.* = comdat ', line):
            if not line.endswith('= comdat any'):
                raise ValueError("Mach-Oへ同等に移せないCOMDAT選択です: " + line)
            continue
        if line.startswith('@') and not line.startswith('@llvm.'):
            continue  # 上で検証した宣言のみ。実体はMEM1の原作配置を参照する。
        if line.startswith("target triple"):
            out.append('target triple = "' + IOS_TRIPLE + '"')
            continue
        if line.startswith("target datalayout"):
            out.append('target datalayout = "' + IOS_LAYOUT + '"')
            continue
        if line.startswith("define "):
            inside = True
            function_start = len(out)
            function_prefix = []
            if re.search(r'\bcomdat\b', line):
                if not re.search(r'\b(?:linkonce_odr|weak_odr)\b', line):
                    raise ValueError("ODR以外のCOMDAT関数は未対応です")
                # Mach-Oは同じODRリンケージで重複定義を統合する。ELFのグループ属性だけ除く。
                line = re.sub(r'\s+comdat(?:\(\$[^)]+\))?', '', line)
        prefix = []
        if inside:
            def fold_guest_word(match):
                value = int(match[1])
                if not FIXED_BASE <= value < FIXED_BASE + (1 << 32):
                    raise ValueError("未対応のゲストアドレス定数です")
                return str(value - FIXED_BASE)
            line = guest_word_constant.sub(fold_guest_word, line)
            def data_pointer(address):
                base = base_load(prefix)
                value, pointer = fresh(), fresh()
                prefix.extend(["  " + value + " = add i64 " + base + ", " + str(address),
                               "  " + pointer + " = inttoptr i64 " + value + " to ptr"])
                return pointer
            if symbol_pattern:
                line = symbol_pattern.sub(lambda match: data_pointer(data_symbols[match[1]]), line)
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
            # 定数式の中へ動的データ基点のSSA値を入れることはLLVMでは禁止される。
            # 内側から通常命令へ変換する。元の定数式に入る添字はすべて定数である。
            expressions = re.compile(r'\b(getelementptr(?: inbounds)?|ptrtoint|inttoptr|bitcast|addrspacecast)\s*\(([^()]*)\)')
            while True:
                found = next((m for m in expressions.finditer(line) if '%orre.ios.' in m[2]), None)
                if found is None:
                    break
                value = fresh()
                prefix.append('  ' + value + ' = ' + found[1] + ' ' + found[2])
                line = line[:found.start()] + value + line[found.end():]
        elif str(FIXED_BASE) in line or constant.search(line):
            raise ValueError("グローバル初期値内のゲストポインター再配置は未実装です")
        # 基点と定数アドレスの計算を関数入口へ置く。PHI入力でも定義が全経路を支配する。
        # orre_guest_baseは関数実行中に変更しないというランタイム契約に基づく。
        function_prefix.extend(prefix)
        out.append(line)
        if line == "}":
            insertion = function_start + 1
            while insertion < len(out) and (not out[insertion].strip() or out[insertion].lstrip().startswith(';')):
                insertion += 1
            if insertion < len(out) and re.match(r'^(?:"[^"\n]+"|[-\w.$]+):', out[insertion]):
                insertion += 1
            out[insertion:insertion] = function_prefix
            inside = False
    out.append("@orre_guest_base = external global i64, align 8")
    result = "\n".join(out) + "\n"
    if str(FIXED_BASE) in result:
        raise ValueError("固定1TiBアドレスが残っています")
    return result
