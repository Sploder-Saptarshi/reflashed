"""Reads globals of Flash Player 35's arm64 Mach-O (the debugger build has its symbols)."""

import struct

from abc_file import abc_global

SEGMENT_64 = 0x19
SYMBOL_TABLE = 2


class MachO:
    def __init__(self, path):
        with open(path, 'rb') as file:
            self.data = file.read()
        magic, _, _, _, command_count = struct.unpack_from('<5I', self.data)
        assert magic == 0xFEEDFACF, 'not a 64-bit Mach-O'
        self.segments = []
        self.symbols = {}
        position = 32
        for _ in range(command_count):
            command, size = struct.unpack_from('<2I', self.data, position)
            if command == SEGMENT_64:
                self.segments.append(struct.unpack_from('<4Q', self.data, position + 24))
            elif command == SYMBOL_TABLE:
                self.read_symbols(*struct.unpack_from('<3I', self.data, position + 8))
            position += size

    def read_symbols(self, table, count, strings):
        for name, kind, _, _, value in struct.iter_unpack('<IBBhQ', self.data[table : table + 16 * count]):
            if not kind & 0xE0 and kind & 0x0E == 0x0E:  # defined in a section, not for debuggers
                start = strings + name
                self.symbols[self.data[start : self.data.index(b'\0', start)].decode('latin-1')] = value

    def read(self, address, length):
        for start, size, offset, _ in self.segments:
            if start <= address < start + size:
                return self.data[offset + address - start : offset + address - start + length]
        raise SystemExit(f'address {address:x} not in a segment')

    def abc(self, library):
        """The ABC of "builtin" or "avmglue\""""
        length = self.symbols[f'__ZN7avmplus8NativeID18{library}_abc_lengthE']
        length = struct.unpack('<I', self.read(length, 4))[0]
        return self.read(self.symbols['_' + abc_global(library)], length)
