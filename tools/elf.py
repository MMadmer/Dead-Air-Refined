# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What a 64-bit program of Linux says of itself: the identity of its build."""
import struct

MAGIC = b"\x7fELF\x02"
NOTE_SEGMENT = 4
BUILD_ID = 3


def is_program(path):
    """Whether it is a program or a library of 64-bit Linux at all."""
    with open(path, "rb") as file:
        return file.read(5) == MAGIC


def build_id(path):
    """In hexadecimal, or None for what is no program of Linux or names no build. A file of its symbols has the same one."""
    with open(path, "rb") as file:
        head = file.read(64)
        if head[:5] != MAGIC:
            return None
        segments, = struct.unpack_from("<Q", head, 32)
        size, count = struct.unpack_from("<2H", head, 54)
        for index in range(count):
            file.seek(segments + size * index)
            kind, _, offset, _, _, length = struct.unpack("<2I4Q", file.read(40))
            if kind != NOTE_SEGMENT:
                continue
            file.seek(offset)
            notes, at = file.read(length), 0
            while at + 12 <= len(notes):
                name, body, note = struct.unpack_from("<3I", notes, at)
                start = at + 12 + (name + 3 & ~3)
                if note == BUILD_ID and notes[at + 12:at + 15] == b"GNU":
                    return notes[start:start + body].hex()
                at = start + (body + 3 & ~3)
    return None
