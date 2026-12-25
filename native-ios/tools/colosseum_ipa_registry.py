"""Verify the boot function table in the final unsigned iPhone executable."""
import struct

from colosseum_boot_callbacks import BOOT_CALLBACKS
from colosseum_error_abi import CALLBACK, CALLBACK_ADDRESS, DECREMENTER_ABI, DECREMENTER_ADDRESS, DECREMENTER_HANDLER
from colosseum_symbol_namespace import HEADER, LOAD, LC_SYMTAB, NLIST, N_STAB, N_TYPE, SYMTAB
from symbol_bindings import word_signature


REQUIRED_ENTRIES = {
    **BOOT_CALLBACKS,
    0x800055E0: ('colo_game_main', 'iip'),
    CALLBACK_ADDRESS: (CALLBACK, None),
    DECREMENTER_ADDRESS: (DECREMENTER_HANDLER, word_signature(DECREMENTER_ABI)),
}
LC_SEGMENT_64 = 0x19
LC_DYLD_CHAINED_FIXUPS = 0x80000034
SEGMENT = struct.Struct('<II16sQQQQiiII')
ROW = struct.Struct('<I4xQQQQ')
OFFSET_MASK = (1 << 36) - 1
# ARM64 unauthenticated DYLD_CHAINED_PTR_64_OFFSET: low 36 bits are the
# image-relative target and bits 51..62 represent chain distance.
REBASE_BITS = OFFSET_MASK | (((1 << 12) - 1) << 51)


class ExecutableTable:
    def __init__(self, data):
        self.data = data
        if len(data) < HEADER.size:
            raise ValueError('GC6E01の実行ファイルのMach-Oヘッダーがありません')
        magic, cpu, subtype, file_type, commands, command_bytes, _, _ = HEADER.unpack_from(data)
        if (magic, cpu, subtype, file_type) != (0xFEEDFACF, 0x0100000C, 0, 2):
            raise ValueError('GC6E01のiPhone ARM64実行ファイルが必要です')
        pos, end = HEADER.size, HEADER.size + command_bytes
        symtab, segments, self.offset_fixups = None, [], False
        if end > len(data):
            raise ValueError('GC6E01の実行ファイルのロードコマンドが範囲外です')
        for _ in range(commands):
            if pos + LOAD.size > end:
                raise ValueError('GC6E01の実行ファイルのロードコマンドが不足しています')
            kind, size = LOAD.unpack_from(data, pos)
            if size < LOAD.size or pos + size > end:
                raise ValueError('GC6E01の実行ファイルのロードコマンドサイズが不正です')
            if kind == LC_SEGMENT_64:
                if size < SEGMENT.size:
                    raise ValueError('GC6E01の実行ファイルのセグメントが不正です')
                _, _, raw, addr, virtual_size, start, length, _, access, _, _ = SEGMENT.unpack_from(data, pos)
                if start + length > len(data) or length > virtual_size:
                    raise ValueError('GC6E01の実行ファイルのセグメントが範囲外です')
                if length:
                    segments.append((raw.rstrip(b'\0'), addr, start, length, access))
            elif kind == LC_SYMTAB:
                if size != SYMTAB.size or symtab is not None:
                    raise ValueError('GC6E01の実行ファイルのシンボル表が不正です')
                symtab = SYMTAB.unpack_from(data, pos)[2:]
            elif kind == LC_DYLD_CHAINED_FIXUPS:
                self.offset_fixups = True
            pos += size
        text = [address for name, address, _, _, _ in segments if name == b'__TEXT']
        if pos != end or len(text) != 1 or symtab is None:
            raise ValueError('GC6E01の実行ファイルの基点またはシンボル表がありません')
        self.base, = text
        self.segments = segments
        syms, rows, strings, string_bytes = symtab
        if not end <= syms <= syms + rows * NLIST.size <= strings <= strings + string_bytes <= len(data):
            raise ValueError('GC6E01の実行ファイルのシンボル表が範囲外です')
        names = bytes(data[strings:strings + string_bytes])
        self.symbols = {}
        for index in range(rows):
            name, flags, _, _, address = NLIST.unpack_from(data, syms + index * NLIST.size)
            if flags & N_STAB or (flags & N_TYPE) != 0x0E:
                continue
            terminal = names.find(b'\0', name)
            if terminal < 0:
                raise ValueError('GC6E01の実行ファイルのシンボル名が範囲外です')
            self.symbols[names[name:terminal]] = address

    def locate(self, address, length, executable=False):
        matches = [(start + address - base, size - (address - base))
                   for _, base, start, size, access in self.segments
                   if base <= address < base + size and length <= base + size - address and
                   (not executable or access & 4)]
        if len(matches) != 1:
            raise ValueError('GC6E01の実行ファイルに関数表の参照先がありません')
        return matches[0]

    def symbol(self, name):
        address = self.symbols.get(name)
        if address is None:
            raise ValueError('GC6E01の実行ファイルの関数表がありません: ' + name.decode('ascii'))
        return address

    def rebase(self, word, executable=False):
        address = word
        if not word:
            raise ValueError('GC6E01の実行ファイルの関数表に空の参照先があります')
        if self.offset_fixups and word & ~REBASE_BITS == 0:
            address = self.base + (word & OFFSET_MASK)
        self.locate(address, 1, executable=executable)
        return address

    def label(self, pointer):
        offset, available = self.locate(self.rebase(pointer), 1)
        end = self.data.find(b'\0', offset, offset + min(available, 256))
        if end < 0:
            raise ValueError('GC6E01の実行ファイルの関数表ラベルが範囲外です')
        return self.data[offset:end].decode('ascii')


def verify_ipa_boot_registry(data, expected_count, required=REQUIRED_ENTRIES):
    table = ExecutableTable(data)
    pos, _ = table.locate(table.symbol(b'_orre_colosseum_function_count'), 8)
    count, = struct.unpack_from('<Q', data, pos)
    if count != expected_count or count < len(required):
        raise ValueError('GC6E01の実行ファイルのDOL関数表の件数が一致しません')
    pos, _ = table.locate(table.symbol(b'_orre_colosseum_functions'), count * ROW.size)
    previous, checked = 0, set()
    for index in range(count):
        address, target, name_ptr, _, abi_ptr = ROW.unpack_from(data, pos + index * ROW.size)
        if address <= previous:
            raise ValueError('GC6E01の実行ファイルの関数表に重複または順序の異常があります')
        previous = address
        resolved = table.rebase(target, executable=True)
        if address not in required:
            continue
        name, abi = required[address]
        raw = name.encode('ascii')
        native = (table.symbols.get(b'_' + raw), table.symbols.get(b'_orre_gc6_native_' + raw))
        if (resolved not in native or table.label(name_ptr) != name or
                (table.label(abi_ptr) if abi_ptr else None) != abi):
            raise ValueError(f'GC6E01の実行ファイルの起動関数の接続先またはABIが一致しません: {address:08x} {name}')
        checked.add(address)
    if missing := required.keys() - checked:
        raise ValueError('GC6E01の実行ファイルの起動関数が不足しています: ' +
                         ', '.join(f'{address:08x}' for address in sorted(missing)))
    return len(checked)
