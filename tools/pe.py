# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What a 64-bit program of Windows says of itself: what it imports and exports, its version strings, its symbols."""
import re
import struct
import uuid
from pathlib import Path


class Program:
    def __init__(self, path):
        self.path = Path(path)
        self.data = self.path.read_bytes()
        pe = self.u32(0x3C)
        if self.data[:2] != b"MZ" or self.data[pe:pe + 4] != b"PE\0\0":
            raise ValueError(f"{path} is no program")
        self.stamp = self.u32(pe + 8)
        optional = pe + 24
        self.image_size = self.u32(optional + 56)
        self.directories = optional + 112
        table = optional + struct.unpack_from("<H", self.data, pe + 20)[0]
        count = struct.unpack_from("<H", self.data, pe + 6)[0]
        # Of a section: its size in memory, its address, its size in the file, its place in the file.
        self.sections = [struct.unpack_from("<IIII", self.data, table + 40 * i + 8) for i in range(count)]

    def u32(self, at):
        return struct.unpack_from("<I", self.data, at)[0]

    def at(self, address):
        for size, begin, there, raw in self.sections:
            if begin <= address < begin + max(size, there):
                return raw + address - begin
        raise ValueError(f"{self.path} has no address {address:#x}")

    def text(self, at):
        return self.data[at:self.data.index(b"\0", at)].decode("ascii", "replace")

    def exports(self):
        """The names it exports."""
        if not (address := self.u32(self.directories)):
            return set()
        table = self.at(address)
        names = self.at(self.u32(table + 32))
        return {self.text(self.at(self.u32(names + 4 * i))) for i in range(self.u32(table + 24))}

    def imports(self):
        """The libraries it does not start without."""
        found = set()
        if address := self.u32(self.directories + 8):
            row = self.at(address)
            while name := self.u32(row + 12):
                found.add(self.text(self.at(name)))
                row += 20
        return found

    def version_string(self, key):
        """A string of its version resource, or None."""
        at = self.data.find((key + "\0").encode("utf-16-le"))
        if at < 0:
            return None
        # The value begins at the next multiple of four; the header before the key holds its length in characters.
        start = at + 2 * (len(key) + 1)
        start += (start - (at - 6)) % 4
        end = start + 2 * struct.unpack_from("<H", self.data, at - 4)[0]
        return self.data[start:end].decode("utf-16-le").rstrip("\0")

    def symbols(self):
        """Its .pdb: the name of the file and the identity both carry, or None."""
        for found in re.finditer(rb"RSDS(.{16})(.{4})([^\0]+)\0", self.data, re.DOTALL):
            name = found[3].decode("utf-8", "replace").replace("\\", "/").rsplit("/", 1)[-1]
            if name.lower().endswith(".pdb"):
                return name, uuid.UUID(bytes_le=found[1]), struct.unpack("<I", found[2])[0]
        return None


def pdb_identity(path):
    """The identity a .pdb carries (its stream 1, in the container of Microsoft's program databases)."""
    with open(path, "rb") as file:
        head = file.read(56)
        if not head.startswith(b"Microsoft C/C++ MSF 7.00\r\n"):
            raise ValueError(f"{path} holds no symbols")
        block, _, _, size, _, place = struct.unpack_from("<6I", head, 32)

        def read(blocks):
            for one in blocks:
                file.seek(one * block)
                yield file.read(block)

        def words(data):
            return struct.unpack(f"<{len(data) // 4}I", data)

        count = -(-size // block)
        pages = -(-4 * count // block)
        file.seek(place * block)
        directory = words(b"".join(read(words(file.read(pages * block))[:count]))[:size // 4 * 4])
        sizes = [0 if one == 0xFFFFFFFF else one for one in directory[1:1 + directory[0]]]
        first = 1 + directory[0] + -(-sizes[0] // block)
        file.seek(directory[first] * block)
        return uuid.UUID(bytes_le=file.read(28)[12:28])
