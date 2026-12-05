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


def rewrite_musyx_stream_alias(text):
    # この読み取りでは既にゲストメモリーを指している。ホスト上のARAM転送は同じ領域を同期して扱い、
    # GameCubeの非キャッシュ別名を加えるとCPUのデータ窓を外れてしまう。
    alias = re.compile(r'^(  (?P<pointer>%[-.\w]+) = getelementptr i8, ptr %[-.\w]+, i32 )1073741824'
                       r'(?=\n  %[-.\w]+ = load i32, ptr (?P=pointer), align 4$)', re.M)
    for name in ('streamHandle', 'sndStreamARAMUpdate'):
        function = re.compile(r'(^define [^\n]*@' + name + r'\([^\n]*\) [^\n]*\{\n)(.*?)(^\})',
                              re.M | re.S)
        matches = list(function.finditer(text))
        if len(matches) != 1:
            raise ValueError('固定版のMusyXストリーム関数が一致しません: ' + name)
        match = matches[0]
        body, count = alias.subn(r'\g<1>0', match[2])
        if count != 1:
            raise ValueError('固定版のMusyX予測値の読み取りが一致しません: ' + name)
        text = text[:match.start(2)] + body + text[match.end(2):]
    return text


def rewrite_particle_buffer_alias(text):
    # iOSでは頂点の書き込みと描画参照が同じMEM1領域を共有する。
    # 単一・二重バッファーの生成と、解放前の逆変換を一緒に変更する。
    value = r'%[-.\w]+'
    add_alias = rf'^(  {value} = getelementptr i8, ptr {value}, i32 )1073741824$'
    remove_alias = rf'^(  {value} = sub i32 {value}, )1073741824$'
    for name, conversion, expected in (
        ('_ZN17peRenderContainerC2EP13peEmitterNodemtP7GSgfxVF13GSgfxPrimTypehhb', add_alias, 2),
        ('_ZN17peRenderContainerD2Ev', remove_alias, 1),
    ):
        function = re.compile(r'(^define [^\n]*@' + name + r'\([^\n]*\) [^\n]*\{\n)(.*?)(^\})',
                              re.M | re.S)
        matches = list(function.finditer(text))
        if len(matches) != 1:
            raise ValueError('固定版のパーティクル用バッファー関数が一致しません: ' + name)
        match = matches[0]
        body, count = re.subn(conversion, r'\g<1>0', match[2], flags=re.M)
        if count != expected:
            raise ValueError('パーティクル用バッファーの別名変換が一致しません: ' + name)
        text = text[:match.start(2)] + body + text[match.end(2):]
    return text


def bind_render_pre_update_timing(text):
    begin = '@orre_xd_render_pre_update_begin'
    end = '@orre_xd_render_pre_update_end'
    call = re.compile(r'^  call void @_Z28GSgfxRenderModuleDoPreUpdatef\(float noundef %[-.\w]+\) #\d+$', re.M)
    timed, count = call.subn(lambda match: f'  %orre.render.pre_update = call i32 {begin}()\n'
                                           f'{match[0]}\n  call void {end}(i32 %orre.render.pre_update)', text)
    if count != 1 or begin in text or end in text:
        raise ValueError('固定版の描画前更新の呼出しが一致しません')
    return timed + f'\ndeclare i32 {begin}()\ndeclare void {end}(i32)\n'


def rewrite_musyx_interpolation(text):
    function = re.compile(r'(^define [^\n]*@mix_voice\([^\n]*\) [^\n]*\{\n)(.*?)(^\})', re.M | re.S)
    matches = list(function.finditer(text))
    if len(matches) != 1:
        raise ValueError('固定版のMusyXミキサー関数が一致しません')
    mixer = matches[0]
    value = r'%[-.\w]+'
    interpolation = re.compile(
        rf'^  (?P<product>{value}) = mul i32 (?P<difference>%sub), (?P<fraction>{value})\n'
        rf'  (?P<term>{value}) = ashr i32 (?P=product), 16\n'
        rf'(?=  {value} = add i32 {value}, (?P=term)$)', re.M)
    # 符号付き16ビット標本の差とQ0.16位相の積は、符号付き32ビットに収まらない。
    # シフト後は従来どおりi32で扱い、負数を丸める算術シフトも維持する。
    body, count = interpolation.subn(
        r'  %orre.musyx.difference = sext i32 \g<difference> to i64' '\n'
        r'  %orre.musyx.fraction = zext i32 \g<fraction> to i64' '\n'
        r'  %orre.musyx.product = mul i64 %orre.musyx.difference, %orre.musyx.fraction' '\n'
        r'  %orre.musyx.term = ashr i64 %orre.musyx.product, 16' '\n'
        r'  \g<term> = trunc i64 %orre.musyx.term to i32' '\n', mixer[2])
    if count != 1:
        raise ValueError('固定版のMusyX線形補間が一致しません')
    return text[:mixer.start(2)] + body + text[mixer.end(2):]


def rewrite(text, data_symbols=None, allow_dispatch=False, allow_extra=False, function_aliases=(), allow_variadic=False):
    data_symbols = data_symbols or {}
    for name, address in data_symbols.items():
        if not isinstance(address, int) or not (0x80000000 <= address < 0x81800000 or
                                                (allow_extra and 0x10000000 <= address < 0x11000000)):
            raise ValueError("未対応のデータ配置です: " + name)
    if "@orre_guest_base" in text:
        raise ValueError("入力に予約済みシンボルorre_guest_baseが存在します")
    rejected = ['section "colo_fixups"', 'section "colo_ctors"', '@llvm.global_ctors', 'thread_local', 'blockaddress(']
    if not allow_variadic: rejected.append('llvm.va_start')
    for token in rejected:
        if token in text:
            raise ValueError("この検証では未対応の再配置または初期化です: " + token)
    if '@colo_fn(' in text and not allow_dispatch:
        raise ValueError("関数テーブルの登録を必要とする間接呼び出しは未許可です")
    names = r'(?:[-a-zA-Z$._][-a-zA-Z$._0-9]*|"[^"\n]+")'
    for line in text.splitlines():
        if not line.startswith('@') or line.startswith('@llvm.'): continue
        alias = re.match(r'^@(' + names + r') = .*?\balias .+\(.*\), ptr @' + names + r'$', line)
        if alias and alias[1].strip('"') in function_aliases: continue
        match = re.match(r'^@(' + names + r') = external (?:(?:dso_local|unnamed_addr|local_unnamed_addr) )*(?:global|constant) ', line)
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
    mem_copy_call = re.compile(r'\bcall\s+[^@\n]*@(?:memcpy|memmove|llvm\.memcpy\.[\w.]+|llvm\.memmove\.[\w.]+)\(')
    raw_pointer = re.compile(r'inttoptr \(i32 (-?\d+) to ptr\)')
    guest_word_constant = re.compile(r"ptrtoint \(ptr inttoptr \(i64 (\d+) to ptr\) to i32\)")
    symbol_pattern = (re.compile(r'@(' + '|'.join(re.escape(name) for name in sorted(data_symbols, key=len, reverse=True)) + r')(?![-\w.$])')
                      if data_symbols else None)
    for line in text.splitlines():
        if re.match(r'^\$.* = comdat ', line):
            if not line.endswith('= comdat any'):
                raise ValueError("Mach-Oへ同等に移せないCOMDAT選択です: " + line)
            continue
        if line.startswith('@') and not line.startswith('@llvm.'):
            alias = re.match(r'^@(' + names + r') = .*?\balias .+\(.*\), ptr @' + names + r'$', line)
            if alias and alias[1].strip('"') in function_aliases: out.append(line)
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
            line = line.replace(' section ".text.startup"', '')  # 実行順は明示的な初期化登録表が保持する。
            if re.search(r'\bcomdat\b', line):
                if not re.search(r'\b(?:linkonce_odr|weak_odr)\b', line):
                    raise ValueError("ODR以外のCOMDAT関数は未対応です")
                # Mach-Oは同じODRリンケージで重複定義を統合する。ELFのグループ属性だけ除く。
                line = re.sub(r'\s+comdat(?:\(\$[^)]+\))?', '', line)
        prefix = []
        if inside:
            # inrangeは定数GEPだけの最適化用制約。動的基点の命令化では外し、アドレス計算は保つ。
            line = re.sub(r'\bgetelementptr (inbounds )?inrange\(-?\d+,\s*-?\d+\)\s*',
                          lambda m: 'getelementptr ' + (m[1] or ''), line)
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
            # コピー元が生の32ビット値の場合も、読み書きするデータとしてMEM1へ移す。
            # SDKに渡すコールバックIDとは用途が異なる。
            copy = mem_copy_call.search(line)
            if copy:
                def copy_pointer(match):
                    address = int(match[1]) & 0xffffffff
                    return data_pointer(address) if 0x80000000 <= address < 0x81800000 else match[0]
                line = line[:copy.end()] + raw_pointer.sub(copy_pointer, line[copy.end():])
            # 元のOR演算は4GiB境界を前提とする。確保先も同じ境界に制限する。
            # 同じ数値をMusyXが64bitフラグにも使う。befixが付けたSSA名のアドレス式に限定する。
            match = (re.search(r"\bor i64 (.+), " + str(FIXED_BASE) + r"$", line)
                     if re.match(r'^\s*%colo\.a\d+ = ', line) else None)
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
            expressions = re.compile(r'\b(getelementptr(?: inbounds)?|ptrtoint|inttoptr|bitcast|addrspacecast)\s*\(')
            while True:
                found = None
                for candidate in reversed(list(expressions.finditer(line))):
                    depth, quoted, end = 1, False, candidate.end()
                    while end < len(line) and depth:
                        char = line[end]
                        if char == '"': quoted = not quoted
                        if not quoted:
                            if char == '(': depth += 1
                            elif char == ')': depth -= 1
                        end += 1
                    if depth: raise ValueError('LLVM定数式の括弧が閉じていません')
                    body = line[candidate.end():end - 1]
                    if '%orre.ios.' in body:
                        found = (candidate, body, end); break
                if found is None:
                    break
                expression, body, end = found
                value = fresh()
                prefix.append('  ' + value + ' = ' + expression[1] + ' ' + body)
                line = line[:expression.start()] + value + line[end:]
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
    if re.search(r'^\s*%colo\.a\d+ = or i64 .*, ' + str(FIXED_BASE) + r'$', result, re.M):
        raise ValueError("固定1TiBのアドレス計算が残っています")
    return result
