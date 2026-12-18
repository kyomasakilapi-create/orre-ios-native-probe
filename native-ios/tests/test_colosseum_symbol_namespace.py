"""Verify name separation without changing Mach-O symbol indices."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_symbol_namespace import (HEADER, LC_SYMTAB, N_INDR, NLIST, SYMTAB,
                                         ObjectSymbols, collision_plan, rewrite_gc6_objects)


def write_object(path, rows):
    names = bytearray(b'\0')

    def index(name):
        start = len(names)
        names.extend(name + b'\0')
        return start

    records = bytearray()
    for name, flags, value_or_target in rows:
        name_index = index(name)
        value = index(value_or_target) if isinstance(value_or_target, bytes) else value_or_target
        records.extend(NLIST.pack(name_index, flags, 0, 0, value))
    symbol_offset = HEADER.size + SYMTAB.size + 8
    path.write_bytes(HEADER.pack(0xFEEDFACF, 0x0100000C, 0, 1, 1, SYMTAB.size, 0, 0) +
                     SYMTAB.pack(LC_SYMTAB, SYMTAB.size, symbol_offset, len(rows),
                                 symbol_offset + len(records), len(names)) +
                     b'\x01\x02\x03\x04\x05\x06\x07\x08' + records + names)


class ColosseumSymbolNamespace(unittest.TestCase):
    def test_keeps_relocation_indices_and_shared_imports(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            xd, gc6, table = (root / name for name in ('xd.o', 'gc6.o', 'table.o'))
            write_object(xd, [(b'_entry', 0x0F, 24), (b'_host', 0x01, 0)])
            write_object(gc6, [(b'_entry', 0x0F, 48), (b'_host', 0x01, 0), (b'_alias', N_INDR | 1, b'_entry')])
            write_object(table, [(b'_entry', 0x01, 0), (b'_orre_gc6_table', 0x0F, 56)])
            mapping = collision_plan([xd], [gc6])
            self.assertEqual(mapping, {b'_entry': b'_orre_gc6_native_entry'})
            first, second = rewrite_gc6_objects([gc6, table], mapping, root / 'out')
            original = ObjectSymbols(gc6.read_bytes())
            modified = ObjectSymbols(first.read_bytes())
            self.assertEqual(original.symbols, modified.symbols)
            self.assertEqual(modified.contents[HEADER.size + SYMTAB.size:modified.symbols],
                             original.contents[HEADER.size + SYMTAB.size:original.symbols])
            actual = list(modified.external())
            self.assertEqual([(offset, kind) for offset, _, kind, _ in actual],
                             [(offset, kind) for offset, _, kind, _ in original.external()])
            self.assertEqual(actual[0][1:], (b'_orre_gc6_native_entry', 0x0E, 48))
            self.assertEqual(actual[1][1:], (b'_host', 0, 0))
            self.assertEqual(modified.name(actual[2][3]), b'_orre_gc6_native_entry')
            self.assertEqual([name for _, name, _, _ in ObjectSymbols(second.read_bytes()).external()],
                             [b'_orre_gc6_native_entry', b'_orre_gc6_table'])


if __name__ == '__main__':
    unittest.main()
