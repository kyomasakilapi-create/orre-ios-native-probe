"""固定版GC6E01の静的検査で使う原作シンボルとREL配置。"""
import json
import re


FUNCTION_ARRAY_REFS = {
    'game/gs_npc_event_candidate_800324A0.c': {
        '_sysvarsProcessData__FP16sysvarsFuncEntryPc': 0x80033278,
        'fn_80034280': 0x80034280,
        'cardeBattleRun': 0x80034FB4,
    },
}
DATA_ALIAS = re.compile(r'^@(lbl_[0-9A-F]{8})__c\d+ = external\b[^\n]*\b(?:global|constant) ', re.M)


def data_references(symbols, report, source_path, text):
    known = {**symbols['data'], **symbols.get('locals', {}).get(source_path, {}), **report.get('extern', {})}
    # 上流fixconfが型衝突を分離したブロックスコープ別名を、確認済みのデータ実体へ戻す。
    for match in DATA_ALIAS.finditer(text):
        base = match[1]
        if base in known:
            alias = match[0].split(' = ', 1)[0].removeprefix('@')
            address = known[base]
            if alias in known and known[alias] != address:
                raise ValueError('固定版GC6E01のデータ別名が一致しません: ' + alias)
            known[alias] = address
    for name, expected in FUNCTION_ARRAY_REFS.get(source_path, {}).items():
        if symbols['funcs'].get(name) != expected:
            raise ValueError('固定版GC6E01の関数アドレスが一致しません: ' + name)
        known[name] = expected
    return known


def rel_ranges(build):
    """AOT変換用。実行には同じ配置での検証済みRELローダーが別途必要。"""
    rows = json.loads((build / 'rels.json').read_text(encoding='utf-8'))
    ranges, ids = {}, set()
    previous = 0x81C00000
    if len(rows) != 25:
        raise ValueError('固定版GC6E01のREL件数が一致しません')
    for row in rows:
        name, ident = row['name'], row['id']
        start, stop = row['base'], row['base'] + row['size']
        bss, end = row['bss'], row['bss'] + row['bss_size']
        if (name in ranges or not 0 < ident < 256 or ident in ids or
                not previous <= start < stop <= bss <= end <= 0x82000000 or start % 4096 or bss % 64):
            raise ValueError('固定版GC6E01のREL配置が不正です: ' + name)
        ids.add(ident)
        ranges[name] = ((start, stop), (bss, end))
        previous = end
    return ranges


def rel_layouts(build):
    """固定配置と上流の未リンク節表を、モジュール名とIDで照合する。"""
    placements = rel_ranges(build)
    headers = json.loads((build.parent / 'tools/rel_headers.json').read_text(encoding='utf-8'))
    rows = json.loads((build / 'rels.json').read_text(encoding='utf-8'))
    if headers.keys() != placements.keys():
        raise ValueError('固定版GC6E01のREL節表の一覧が一致しません')
    for row in rows:
        name = row['name']
        header = headers[name]
        sections = header['sections']
        if ((header['id'], header['size'], header['bss']) != (row['id'], row['size'], row['bss_size']) or
                not 1 <= len(sections) <= 255 or sections[0] != [0, 0]):
            raise ValueError('固定版GC6E01のRELヘッダーが一致しません: ' + name)
        executable = []
        for flags, size in sections:
            offset = flags & ~1
            if not 0 <= offset <= offset + size <= row['size'] or (
                    not offset and (flags or size > row['bss_size'])):
                raise ValueError('固定版GC6E01のREL節が範囲外です: ' + name)
            if flags & 1:
                start = row['base'] + offset
                if start % 4 or size < 4 or size % 4:
                    raise ValueError('固定版GC6E01のREL実行節が不正です: ' + name)
                executable.append((start, start + size))
        if executable != [(row['text'], row['text'] + row['text_size'])]:
            raise ValueError('固定版GC6E01のREL実行節が一致しません: ' + name)
        yield {**row, 'sections': sections, 'executable': executable}
