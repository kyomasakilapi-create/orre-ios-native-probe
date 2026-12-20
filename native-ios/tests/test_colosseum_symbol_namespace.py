"""Verify name separation without changing Mach-O symbol indices."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from audit_colosseum_link import RETAIL_PRIVATE, isolate_retail_objects
from colosseum_symbol_namespace import (HEADER, LC_SYMTAB, N_INDR, NLIST, SYMTAB,
                                         ObjectSymbols, collision_plan, rewrite_gc6_objects)


def write_object(path, rows):
    names = bytearray(b'\0')

    def index(name):
        start = len(names)
        names.extend(name + b'\0')
        return start

    records = bytearray()
    for name, flags, value_or_target, *descriptions in rows:
        description = descriptions[0] if descriptions else 0
        name_index = index(name)
        value = index(value_or_target) if isinstance(value_or_target, bytes) else value_or_target
        records.extend(NLIST.pack(name_index, flags, 0, description, value))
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


    def test_retail_keeps_its_entry_and_owns_its_generated_image(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            guest, caller, table, archive = (root / name for name in ('guest.o', 'boot.o', 'table.o', 'shared.a'))
            entry, image = b'_colo_game_main', b'_orre_compiled_extra'
            driver = b'_orre_gc6e01_retail_enter'
            write_object(guest, [(entry, 0x0F, 24)])
            write_object(caller, [(driver, 0x0F, 20), (image, 0x01, 0)])
            write_object(table, [(name, 0x0F, 48) for name in sorted(RETAIL_PRIVATE - {entry})] + [(entry, 0x01, 0)])
            objects = isolate_retail_objects([guest, caller, table, '-force_load', archive], root / 'out')
            self.assertEqual(objects[-2:], ['-force_load', archive])
            names = lambda path: {name for _, name, _, _ in ObjectSymbols(path.read_bytes()).external()}
            self.assertEqual(names(objects[1]), {driver, b'_orre_gc6_native_orre_compiled_extra'})
            self.assertIn(b'_orre_gc6_native_colo_game_main', names(objects[0]) & names(objects[2]))
            self.assertFalse(RETAIL_PRIVATE & set().union(*(names(path) for path in objects[:3])))


if __name__ == '__main__':
    unittest.main()
