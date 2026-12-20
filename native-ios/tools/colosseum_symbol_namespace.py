"""Separate GC6E01 guest symbols in ARM64 Mach-O link inputs."""
import struct
from collections import Counter
from pathlib import Path


HEADER = struct.Struct('<8I')
LOAD = struct.Struct('<2I')
SYMTAB = struct.Struct('<6I')
NLIST = struct.Struct('<IBBHQ')
MH_MAGIC_64, CPU_TYPE_ARM64, MH_OBJECT = 0xFEEDFACF, 0x0100000C, 1
LC_SYMTAB = 2
N_STAB, N_TYPE, N_EXT = 0xE0, 0x0E, 0x01
N_UNDF, N_INDR, N_WEAK_DEF = 0x0, 0x0A, 0x0080
PREFIX = b'_orre_gc6_native_'


class ObjectSymbols:
    def __init__(self, contents):
        self.contents = contents
        magic, cpu, _, file_type, count, command_bytes, _, _ = HEADER.unpack_from(contents)
        if (magic, cpu, file_type) != (MH_MAGIC_64, CPU_TYPE_ARM64, MH_OBJECT):
            raise ValueError('ARM64のMach-Oオブジェクトが必要です')
        table = []
        offset = HEADER.size
        limit = offset + command_bytes
        if limit > len(contents):
            raise ValueError('Mach-Oのロードコマンド範囲が不正です')
        for _ in range(count):
            command, size = LOAD.unpack_from(contents, offset)
            if size < LOAD.size or offset + size > limit or (command == LC_SYMTAB and size != SYMTAB.size):
                raise ValueError('Mach-Oのロードコマンドが不正です')
            if command == LC_SYMTAB:
                table.append(offset)
            offset += size
        if len(table) != 1 or offset != limit:
            raise ValueError('Mach-Oのシンボル表を一意に確認できません')
        self.command, = table
        _, _, self.symbols, self.count, self.strings, size = SYMTAB.unpack_from(contents, self.command)
        if not limit <= self.symbols <= self.symbols + self.count * NLIST.size <= self.strings <= len(contents):
            raise ValueError('Mach-Oのシンボル表範囲が不正です')
        if size != len(contents) - self.strings:
            raise ValueError('Mach-Oの末尾に文字列表が必要です')
        self.names = contents[self.strings:]

    def name(self, index):
        end = self.names.find(b'\0', index)
        if index < 0 or end < 0:
            raise ValueError('Mach-Oのシンボル名が範囲外です')
        return self.names[index:end]

    def external(self):
        for row in range(self.count):
            offset = self.symbols + row * NLIST.size
            index, flags, _, _, value = NLIST.unpack_from(self.contents, offset)
            if (flags & (N_EXT | N_STAB)) == N_EXT:
                yield offset, self.name(index), flags & N_TYPE, value

    def definitions(self):
        return {name for _, name, kind, value in self.external() if name and (kind != N_UNDF or value)}

    def weak_definitions(self):
        return {name for offset, name, kind, _ in self.external()
                if kind != N_UNDF and NLIST.unpack_from(self.contents, offset)[3] & N_WEAK_DEF}

    def imports(self):
        return {name for _, name, kind, value in self.external() if kind == N_UNDF and not value}

    def renamed(self, mapping):
        edited = bytearray(self.contents)
        indices = {}

        def new_index(name):
            if name not in indices:
                indices[name] = len(edited) - self.strings
                edited.extend(name + b'\0')
            return indices[name]

        for offset, name, kind, value in self.external():
            if name in mapping:
                struct.pack_into('<I', edited, offset, new_index(mapping[name]))
            if kind == N_INDR:
                target = self.name(value)
                if target in mapping:
                    struct.pack_into('<Q', edited, offset + 8, new_index(mapping[target]))
        if indices:
            edited.extend(bytes((-len(edited)) % 8))
            struct.pack_into('<I', edited, self.command + 20, len(edited) - self.strings)
        return bytes(edited)


def external_definitions(objects):
    result = set()
    for path in objects:
        result.update(ObjectSymbols(Path(path).read_bytes()).definitions())
    return result


def namespace_plan(gc6_definitions, names, other_definitions=()):
    if not names <= gc6_definitions or any(not name.startswith(b'_') for name in names):
        raise ValueError('GC6E01向けに分ける外部シンボルの提供元を確認できません')
    mapping = {name: PREFIX + name[1:] for name in names}
    if set(mapping.values()) & (gc6_definitions | set(other_definitions)):
        raise ValueError('GC6E01向けシンボル名がすでに使われています')
    return mapping


def collision_plan(xd_guests, gc6_guests):
    xd, gc6 = external_definitions(xd_guests), external_definitions(gc6_guests)
    return namespace_plan(gc6, xd & gc6, xd)


def rewrite_gc6_objects(objects, mapping, output):
    """Pass all GC6 link inputs that use guest names, including generated tables."""
    output.mkdir(exist_ok=True, parents=True)
    renamed = []
    supplied, weak = Counter(), Counter()
    for i, path in enumerate(objects):
        obj = ObjectSymbols(path.read_bytes())
        supplied.update(obj.definitions() & mapping.keys())
        weak.update(obj.weak_definitions() & mapping.keys())
        destination = output / f'{i:05d}-{path.name}'
        destination.write_bytes(obj.renamed(mapping))
        renamed.append(destination)
    if supplied.keys() != mapping.keys() or any(count != 1 and count != weak[name]
                                               for name, count in supplied.items()):
        raise ValueError('GC6E01側の外部シンボル提供元を一意に確認できません')
    return renamed
