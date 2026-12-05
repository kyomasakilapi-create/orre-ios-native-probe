"""上流リンク順の最初の強い定義を、明示した関数だけに適用する。

上流link.py/link_macos.pyのELFリンクは--allow-multiple-definitionで最初を選ぶ。
ここでは既知の提供元と定義数を照合し、残りを宣言へ置換する。未知の重複は拒否する。
本文の等価性を仮定したODR化や、未解決関数の代用品を生成する処理はない。
"""
from collections import defaultdict
from dataclasses import dataclass
import hashlib
import re

PINNED = {
    'HSD_JObjSetupMatrix': ('game_maximum_GSAPI_particle_psdisp', 9),
    '__fpclassifyf': ('game_maximum_GSAPI_particle_psdisp', 7),
    'acosf': ('game_maximum_GSAPI_baselib_displayfunc', 4),
    'atan2f': ('game_maximum_GSAPI_particle_psinterpret', 4),
    'atan2fInline': ('game_maximum_GSAPI_particle_psdisp', 3),
    'cosf': ('game_maximum_GSAPI_particle_psdisp', 3),
    'fabs': ('game_maximum_GSAPI_particle_generator', 3),
    'fabsf': ('game_maximum_GSAPI_baselib_cobj', 2),
    'fmodf': ('musyx_runtime_synth', 27),
    'sinf': ('game_maximum_GSAPI_particle_psdisp', 4),
    'sqrtf': ('game_maximum_GSAPI_particle_psdisp', 7),
    'tanf': ('game_maximum_GSAPI_particle_psdisp', 3),
}

# COFF treats an ODR group and a strong definition of the same name as duplicates.
# These are the fixed source units that overlap after the strong-definition pass.
COFF_ODR = {
    '_ZN5GSvecC2Ev': ('game_menuField', 10),
    '_ZN8GSscript11tigaVariant10setIntegerEl': ('game_pxdvs_app_floor_floorModule', 9),
    '__fpclassifyf': ('game_maximum_GSAPI_particle_psdisp', 4),
    'fabs': ('game_maximum_GSAPI_particle_generator', 2),
    'sqrtf': ('game_maximum_GSAPI_particle_psdisp', 4),
}

FUNCTION = re.compile(r'^define [^\n]*\n.*?^}', re.M | re.S)
NAME = re.compile(r'@("[^"\n]+"|[-\w.$]+)\(')
NON_STRONG = re.compile(r'\b(internal|private|weak|weak_odr|linkonce|linkonce_odr|available_externally)\b')


@dataclass
class Definition:
    unit: str
    name: str
    start: int
    end: int
    header: str
    body: str


def definitions(unit, text):
    for match in FUNCTION.finditer(text):
        header = match[0].splitlines()[0]
        name = NAME.search(header)
        if name and not NON_STRONG.search(header[:name.start()]):
            yield Definition(unit, name[1].strip('"'), match.start(), match.end(), header, match[0])


def resolve(units, pinned=PINNED, *, coff=False):
    """unitsは上流リンク順の(unit, IR)列。結果と提供元の記録を返す。"""
    units = list(units)
    if len({name for name, _ in units}) != len(units): raise ValueError('単位名が重複しています')
    by_name = {}
    for unit, text in units:
        for definition in definitions(unit, text): by_name.setdefault(definition.name, []).append(definition)
    duplicates = {name: rows for name, rows in by_name.items() if len(rows) > 1}
    if duplicates.keys() != pinned.keys():
        raise ValueError('固定リスト外の重複または不足があります: ' + str(sorted(duplicates.keys() ^ pinned.keys())))
    edits = {}; providers = []
    for name, rows in sorted(duplicates.items()):
        expected_unit, expected_count = pinned[name]
        if (rows[0].unit, len(rows)) != (expected_unit, expected_count):
            raise ValueError('固定版の提供元または定義数が変わりました: ' + name)
        def signature(header):
            prototype = header[:header.rfind(')') + 1]
            return re.sub(r'%(?!struct\.|class\.|union\.)[-\w.$]+', '%argument', prototype)
        if any(signature(row.header) != signature(rows[0].header) for row in rows[1:]):
            raise ValueError('重複定義の呼出規約・型・引数属性が一致しません: ' + name)
        for definition in rows[1:]:
            header = definition.header
            if not header.endswith(' {') or re.search(r'\b(prefix|prologue|personality|comdat)\b', header):
                raise ValueError('宣言への置換に未対応の関数ヘッダーです: ' + name)
            declaration = 'declare ' + header[len('define '):-2]
            edits.setdefault(definition.unit, []).append((definition.start, definition.end, declaration))
        providers.append({'関数名': name, '選択した単位': rows[0].unit, '強い定義数': len(rows),
                          '選択した定義のSHA256': hashlib.sha256(rows[0].body.encode()).hexdigest(),
                          '宣言へ置換する単位': [row.unit for row in rows[1:]]})
    output = {}
    for unit, text in units:
        for start, end, declaration in sorted(edits.get(unit, []), reverse=True): text = text[:start] + declaration + text[end:]
        output[unit] = text
    if coff:
        output, overlaps = resolve_coff_odr(output)
        providers.extend(overlaps)
    return output, providers


def resolve_coff_odr(units):
    from symbol_bindings import parse_signature

    strong, weak = defaultdict(list), defaultdict(list)
    for unit, text in units.items():
        for match in FUNCTION.finditer(text):
            header = match[0].splitlines()[0]
            name = NAME.search(header)
            if not name:
                continue
            prefix = header[:name.start()]
            if not NON_STRONG.search(prefix):
                destination = strong
            elif re.search(r'\b(?:linkonce_odr|weak_odr)\b', prefix):
                destination = weak
            else:
                continue
            symbol = name[1].strip('"')
            destination[symbol].append(Definition(unit, symbol, match.start(), match.end(), header, match[0]))
    if strong.keys() & weak.keys() != COFF_ODR.keys():
        raise ValueError('固定版のCOFFで強い定義とODRの重複が一致しません')
    edits = defaultdict(list)
    providers = []
    for symbol, (unit, count) in COFF_ODR.items():
        (provider,) = strong[symbol]
        if provider.unit != unit or len(weak[symbol]) != count:
            raise ValueError('固定版のCOFFでODRの提供元が一致しません: ' + symbol)
        _, signature = parse_signature(provider.header)
        for definition in weak[symbol]:
            if (parse_signature(definition.header) != (symbol, signature) or
                    not re.search(r'\bcomdat\b', definition.header) or
                    re.search(r'^@[^\n]*\balias\b[^\n]*@' + re.escape(symbol) + r'(?![-\w.$])',
                              units[definition.unit], re.M)):
                raise ValueError('固定版のCOFFでODR呼出ABIまたは別名が一致しません: ' + symbol)
            edits[definition.unit].append((definition.start, definition.end, signature.declaration(symbol)))
        providers.append({'関数名': symbol, '選択した単位': unit, 'ODR定義数': count,
                          '宣言へ置換する単位': [definition.unit for definition in weak[symbol]]})
    output = dict(units)
    for unit, changes in edits.items():
        for start, end, declaration in sorted(changes, reverse=True):
            output[unit] = output[unit][:start] + declaration + output[unit][end:]
    return output, providers
