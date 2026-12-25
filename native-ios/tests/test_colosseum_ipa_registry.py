"""Exercise final executable registry checks with a synthetic rebased image."""
import struct
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_ipa_registry import (ExecutableTable, LC_DYLD_CHAINED_FIXUPS, LC_SEGMENT_64,
                                    ROW, SEGMENT, verify_ipa_boot_registry)
from colosseum_symbol_namespace import HEADER, LC_SYMTAB, NLIST, SYMTAB


BASE = 0x100000000
EXPECTED = {0x80000100: ('first', 'v'), 0x80000104: ('second', 'vi')}
TABLE = 0x100
TEXT = 0x200
STRINGS = 0x300
SYMBOLS = (b'_orre_colosseum_functions', b'_orre_colosseum_function_count',
           b'_first', b'_orre_gc6_native_second', b'_second')


def image(chained=True):
    names = b'\0'
    symbols = bytearray()
    for name, location in zip(SYMBOLS, (TABLE, TABLE + 2 * ROW.size, TEXT, TEXT + 4, TEXT + 28), strict=True):
        symbols.extend(NLIST.pack(len(names), 0x0F, 1, 0, BASE + location))
        names += name + b'\0'
    strings = STRINGS + len(symbols)
    size = strings + len(names)
    commands = SEGMENT.pack(LC_SEGMENT_64, SEGMENT.size, b'__TEXT', BASE, size, 0, size, 5, 5, 0, 0)
    commands += SYMTAB.pack(LC_SYMTAB, SYMTAB.size, STRINGS, len(SYMBOLS), strings, len(names))
    if chained:
        commands += struct.pack('<IIII', LC_DYLD_CHAINED_FIXUPS, 16, 0, 0)
    header = HEADER.pack(0xFEEDFACF, 0x0100000C, 0, 2, 2 + int(chained), len(commands), 0, 0)
    data = bytearray(size)
    data[:len(header + commands)] = header + commands
    data[STRINGS:] = symbols + names
    data[TEXT + 8:TEXT + 26] = b'first\0v\0second\0vi\0'
    addend = 2 << 51 if chained else BASE
    ROW.pack_into(data, TABLE, 0x80000100, TEXT + addend, TEXT + 8 + addend, 0, TEXT + 14 + addend)
    ROW.pack_into(data, TABLE + ROW.size, 0x80000104, TEXT + 4 + addend, TEXT + 16 + addend, 0, TEXT + 23 + addend)
    struct.pack_into('<Q', data, TABLE + ROW.size * 2, 2)
    return data


class IpaRegistryTests(unittest.TestCase):
    def test_final_pointer_label_and_abi_are_verified(self):
        self.assertEqual(verify_ipa_boot_registry(image(), 2, EXPECTED), 2)
        self.assertEqual(verify_ipa_boot_registry(image(chained=False), 2, EXPECTED), 2)

    def test_rejects_missing_repeated_and_misdirected_rows(self):
        for offset, encoding, word, message in (
            (TABLE + ROW.size, '<I', 0x80000108, '不足'),
            (TABLE + ROW.size, '<I', 0x80000100, '重複'),
            (TABLE + 8, '<Q', TEXT + 4, '接続先'),
            (TABLE + ROW.size + 8, '<Q', TEXT + 28, '接続先'),
            (TABLE + 32, '<Q', TEXT + 23, 'ABI'),
            (TABLE + 8, '<Q', 0, '空'),
            (TABLE + ROW.size * 2, '<Q', 3, '件数'),
        ):
            with self.subTest(offset=offset, word=word):
                data = image()
                struct.pack_into(encoding, data, offset, word)
                with self.assertRaisesRegex(ValueError, message):
                    verify_ipa_boot_registry(data, 2, EXPECTED)

    def test_rejects_an_incomplete_mach_header(self):
        with self.assertRaisesRegex(ValueError, 'ヘッダー'):
            ExecutableTable(b'')
        with self.assertRaisesRegex(ValueError, '範囲外'):
            ExecutableTable(image()[:HEADER.size])
