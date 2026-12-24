# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Makes update packs: the cheapest ways to a file from what an installation holds.

The format is src/xrContentSync/UpdatePack.h; what is published where is in
docs/dead-air/AUTO_UPDATE.md ("The update pack"), CONTENT_BUNDLES.md and MOD_UPDATES.md (2.6).

  python update_pack.py engine --archive <new Update.zip> --base <older Update.zip> ...
                               [--older-pack <older Update.pack> ...] --out <new Update.pack>
  python update_pack.py module --index <new .files> --base <older .files> ... [--older-pack <tag>=<older .pack> ...]
                               --out <new .pack>
  python update_pack.py bundle <bundle.xdb0> ... --cache <folder of the bundles and their .chunks> [--check]

An engine pack holds, for each file of the release, the file packed whole, a patch from every
different revision of it among the bases - between programs an image patch, else a frame made with
the old file as its dictionary, whichever is smaller - and the chunks of a large file that is no
program. Of the older packs it lists what leads on to a file of this release, patches and whole files,
so an installation older than the bases arrives by a chain. A module's pack is the same over the packages
of its releases, which lie beside their index. Every pack is read back and proven by
GrizzlyDelta --check-pack, which is the clients' own code, before it takes its name.

Needs the zstandard package.
"""

import argparse
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import zstandard

MAGIC = b"GRZPACK1"
HEAD = struct.Struct("<8sII")
CHUNK_ROW = struct.Struct("<II16s")
CHUNK_MAP_HEAD = struct.Struct("<8s4I32sQQ")
IMAGE_STREAMS = 6
LEVEL = 22
# The client unpacks a whole file as it reads it, in the window its decoder allows by itself.
STREAM_WINDOW = 27
# What the client makes in memory whole (UpdatePack::MaximumFile).
MAXIMUM_FILE = 512 * 1024 * 1024
# A smaller file is taken whole rather than looked at chunk by chunk.
CHUNKS_FROM = 1024 * 1024
# A way is worth its place in the pack when it saves this share of the next larger one.
WORTH = 0.95

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "bin" / "x64" / "Release" / "GrizzlyDelta.exe"


def compressor(size, dictionary=b""):
    """A compressor whose window covers the whole input and its dictionary; without one it is what a stream may have."""
    window = min(max((size + len(dictionary)).bit_length(), 10), 31 if dictionary else STREAM_WINDOW)
    parameters = zstandard.ZstdCompressionParameters.from_level(
        LEVEL, source_size=size, dict_size=len(dictionary), window_log=window, enable_ldm=window >= 24,
        write_checksum=1, write_content_size=1, write_dict_id=0)
    raw = zstandard.ZstdCompressionDict(dictionary, zstandard.DICT_TYPE_RAWCONTENT) if dictionary else None
    return zstandard.ZstdCompressor(compression_params=parameters, dict_data=raw)


def pack(data, dictionary=b""):
    """One frame; data that does not shrink is stored, which the reader tells by the length."""
    frame = compressor(len(data), dictionary).compress(data)
    return frame if dictionary or len(frame) < len(data) else data


def run_tool(tool, *arguments):
    return subprocess.run([str(tool), *map(str, arguments)], capture_output=True, text=True, encoding="utf-8",
                          errors="replace", creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


def is_program(data):
    return data[:2] == b"MZ"


def image_patch(tool, before, after, scratch):
    """The streams of a patch between two builds, each packed; None when the tool finds no patch."""
    out = Path(scratch) / f"{os.urandom(8).hex()}.streams"
    result = run_tool(tool, "--image-patch", before, after, out)
    if result.returncode == 5:
        return None
    if result.returncode:
        raise SystemExit(f"GrizzlyDelta --image-patch failed: {result.stderr.strip()}")
    data = out.read_bytes()
    out.unlink()
    sizes = struct.unpack_from(f"<{IMAGE_STREAMS}I", data)
    at = 4 * IMAGE_STREAMS
    head, frames = b"", b""
    for size in sizes:
        frame = pack(data[at:at + size]) if size else b""
        at += size
        head += struct.pack("<II", size, len(frame))
        frames += frame
    return head + frames


def read_chunk_map(path):
    """The rows (length, key) of a chunk map (ContentChunks.h)."""
    data = Path(path).read_bytes()
    magic, version, _, _, _, target, size, count = CHUNK_MAP_HEAD.unpack_from(data)
    if magic != b"DARCHUNK" or version != 1 or len(data) != CHUNK_MAP_HEAD.size + count * 20:
        raise SystemExit(f"not a chunk map: {path}")
    return target.hex(), size, list(struct.iter_unpack("<I16s", data[CHUNK_MAP_HEAD.size:]))


def chunks_way(data, rows):
    """The chunk table and the frames of the chunks, on every core."""
    compress = zstandard.ZstdCompressor(compression_params=zstandard.ZstdCompressionParameters.from_level(
        LEVEL, source_size=128 * 1024, write_checksum=1, write_content_size=1))
    table, frames, at = [], [], 0
    view = memoryview(data)
    # In batches, so that a bundle of a gigabyte is not held twice.
    batch, held = [], 0
    for index, (length, key) in enumerate(rows):
        batch.append((view[at:at + length], key))
        at += length
        held += length
        if held < 64 * 1024 * 1024 and index + 1 != len(rows):
            continue
        packed = compress.multi_compress_to_buffer([chunk for chunk, _ in batch], threads=-1)
        for (chunk, chunk_key), frame in zip(batch, packed):
            part = frame.tobytes() if len(frame) < len(chunk) else bytes(chunk)
            table.append(CHUNK_ROW.pack(len(chunk), len(part), chunk_key))
            frames.append(part)
        batch, held = [], 0
    if at != len(data):
        raise SystemExit("the chunk map does not cover its file")
    head = pack(b"".join(table))
    return ("chunks", [head, *frames], len(head), len(rows))


class Writer:
    """The records of one pack and the index that names them. Offsets are known once the index is."""

    def __init__(self):
        self.files = []     # (sha256, size, [(word, record bytes, packed size, extra word)])
        self.elsewhere = [] # index lines of other packs

    def file(self, sha256, size, ways):
        self.files.append((sha256, size, ways))

    def index(self, begin):
        lines, at = ["pack 1"], begin
        for sha256, size, ways in self.files:
            lines.append(f"file {sha256} {size}")
            for word, parts, packed, extra in ways:
                lines.append(" ".join(str(item) for item in (word, at, packed, extra) if item != ""))
                at += sum(len(part) for part in parts)
        lines += self.elsewhere
        return ("\n".join(lines) + "\n").encode()

    def write(self, path):
        # The offsets are part of the index, whose packed length moves them: until it stands still.
        begin = HEAD.size
        while True:
            text = self.index(begin)
            packed = pack(text)
            if HEAD.size + len(packed) <= begin:
                break
            begin = HEAD.size + len(packed) + 64
        with open(path, "wb") as out:
            out.write(HEAD.pack(MAGIC, len(packed), len(text)))
            out.write(packed)
            out.write(b"\0" * (begin - HEAD.size - len(packed)))
            for _, _, ways in self.files:
                for _, parts, _, _ in ways:
                    for part in parts:
                        out.write(part)


def parse_index(path):
    """The lines of a pack's index."""
    with open(path, "rb") as file:
        magic, packed, unpacked = HEAD.unpack(file.read(HEAD.size))
        if magic != MAGIC:
            raise SystemExit(f"not an update pack: {path}")
        data = file.read(packed)
    text = data if packed == unpacked else zstandard.ZstdDecompressor().decompress(data, max_output_size=unpacked)
    return text.decode().splitlines()


def own_ways(path):
    """The files packed whole and the patches that lie in this pack itself: (target, size, base or nothing, line)."""
    ways, target, size = [], "", 0
    for line in parse_index(path):
        words = line.split(" ")
        if words[0] == "source":
            break
        if words[0] == "file":
            target, size = words[1], int(words[2])
        elif words[0] in ("whole", "image", "bytes"):
            ways.append((target, size, words[3] if len(words) > 3 else "", line))
    return ways


def chains(older_packs, wanted, bases, whole_here):
    """Index lines for what the older packs hold of the wanted files: the patches that lead on to one or
    to a base of this pack's patches, however many steps before it, and the files packed whole that this
    pack has not."""
    packs = [(tag, path, own_ways(path)) for tag, path in older_packs]
    release = set(wanted) - whole_here
    wanted = wanted | bases
    before = -1
    while before != len(wanted):
        before = len(wanted)
        wanted.update(base for _, _, ways in packs for target, _, base, _ in ways if base and target in wanted)
    lines = []
    for tag, path, ways in packs:
        used = [way for way in ways if way[0] in (wanted if way[2] else release)]
        if not used:
            continue
        lines.append(f"source {tag} {Path(path).name} {Path(path).stat().st_size}")
        target = ""
        for way in used:
            if way[0] != target:
                target = way[0]
                lines.append(f"file {target} {way[1]}")
            lines.append(way[3])
        release -= {way[0] for way in used if not way[2]}
    return lines


class Payload:
    """The files of a release, (hash, size) by path, unpacked under a folder as they are needed."""

    def __init__(self, folder):
        self.folder, self.version, self.files = Path(folder), "", {}

    def extract(self, path):
        """The file on the disk, checked and named by its hash, so equal files are kept once."""
        sha256, _ = self.files[path]
        target = self.folder / sha256
        if not target.exists():
            data = self.read(path)
            if hashlib.sha256(data).hexdigest() != sha256:
                raise SystemExit(f"{path} of {self.version} does not match its release")
            target.write_bytes(data)
        return target


class Archive(Payload):
    """An Update.zip, as its manifest declares it."""

    def __init__(self, archive, folder):
        super().__init__(folder)
        self.zip = zipfile.ZipFile(archive)
        lines = self.zip.read("update-manifest.txt").decode("utf-8").splitlines()
        self.version = lines[1].removeprefix("version=")
        for line in lines[2:]:
            sha256, size, path = line.split("\t")
            self.files[path] = (sha256.lower(), int(size))

    def packed_size(self, path):
        return self.zip.getinfo(path).compress_size

    def read(self, path):
        return self.zip.read(path)


class Module(Payload):
    """A module's release: its file index and, beside it, its packages (docs/dead-air/MOD_UPDATES.md, 2.2)."""

    def __init__(self, index, folder):
        super().__init__(folder)
        self.version, self.records, packages = Path(index).stem, {}, []
        lines = Path(index).read_text(encoding="utf-8").splitlines()
        if not lines or lines[0] != "xms-files 1":
            raise SystemExit(f"not a file index: {index}")
        for line in lines[1:]:
            word, _, rest = line.partition(" ")
            if word == "pack":
                packages.append(Path(index).with_name(rest))
            elif word == "file":
                sha256, size, package, offset, packed, method, path = rest.split(" ", 6)
                self.files[path] = (sha256, int(size))
                self.records[path] = (packages[int(package) - 1], int(offset), int(packed), int(method))

    def packed_size(self, path):
        return self.records[path][2]

    def read(self, path):
        package, offset, packed, method = self.records[path]
        with open(package, "rb") as file:
            file.seek(offset)
            data = file.read(packed)
        return zlib.decompress(data, -15) if method else data


def ways_to(tool, scratch, release, bases, path):
    """Every way to one file of the release that is worth its bytes, with a line for the log."""
    sha256, size = release.files[path]
    in_archive = release.packed_size(path)
    if not size or size > MAXIMUM_FILE:
        return [], f"{path}: {size} bytes, out of the archive only"
    after = release.extract(path)
    data = after.read_bytes()
    ways, notes = [], [f"archive {in_archive}"]

    whole = pack(data)
    limit = in_archive
    if len(whole) < in_archive * WORTH:
        ways.append(("whole", [whole], len(whole), ""))
        limit = len(whole)
        notes.append(f"whole {len(whole)}")

    seen = {sha256}
    for base in bases:
        if path not in base.files or base.files[path][0] in seen or not 0 < base.files[path][1] <= MAXIMUM_FILE:
            continue
        seen.add(base.files[path][0])
        before = base.extract(path)
        old = before.read_bytes()
        found = image_patch(tool, before, after, scratch) if is_program(data) and is_program(old) else None
        word, record = ("image", found) if found else ("bytes", pack(data, old))
        if word == "image" and len(record) > limit * 0.5:
            other = pack(data, old)
            if len(other) < len(record):
                word, record = "bytes", other
        if len(record) < limit * WORTH:
            ways.append((word, [record], len(record), base.files[path][0]))
        notes.append(f"{word} from {base.version} {len(record)}")

    if size >= CHUNKS_FROM and not is_program(data):
        chunk_map = Path(scratch) / f"{sha256}.chunks"
        if run_tool(tool, "--chunk-map", after, chunk_map).returncode:
            raise SystemExit(f"GrizzlyDelta could not cut {path}")
        way = chunks_way(data, read_chunk_map(chunk_map)[2])
        ways.append(way)
        notes.append(f"chunks {sum(map(len, way[1]))} in {way[3]}")
    return ways, f"{path}: " + ", ".join(notes)


def prove(tool, path, folders):
    result = run_tool(tool, "--check-pack", path, *folders)
    if result.returncode:
        raise SystemExit(f"the pack does not make its files: {result.stderr.strip()}")
    return result.stdout.strip()


def make_pack(options, kind, target, bases, older_packs):
    with tempfile.TemporaryDirectory(prefix="update-pack-", dir=options.scratch) as scratch:
        payloads = Path(scratch) / "files"
        payloads.mkdir()
        release = kind(target, payloads)
        bases = [kind(path, payloads) for path in bases]
        # What every base holds already is no news to them, and the older packs know the way there for those before.
        paths = [path for path, (sha256, _) in release.files.items()
                 if not bases or any(base.files.get(path, ("",))[0] != sha256 for base in bases)]
        for path in paths:
            for payload in (release, *bases):
                if path in payload.files:
                    payload.extract(path)

        writer = Writer()
        with ThreadPoolExecutor(max_workers=options.jobs) as pool:
            for path, (ways, note) in zip(paths, pool.map(
                    lambda path: ways_to(options.tool, scratch, release, bases, path), paths)):
                print("  " + note)
                if ways:
                    writer.file(*release.files[path], ways)
        writer.elsewhere = chains(older_packs, {sha256 for sha256, _ in release.files.values()},
                                  {way[3] for _, _, ways in writer.files for way in ways if way[0] in ("image", "bytes")},
                                  {sha256 for sha256, _, ways in writer.files if any(way[0] == "whole" for way in ways)})
        part = Path(str(options.out) + ".part")
        writer.write(part)
        print("  " + prove(options.tool, part, [payloads]))
        os.replace(part, options.out)
        print(f"{options.out}: {os.path.getsize(options.out)} bytes")


def engine(options):
    # A release's tag is its version, and the name of its pack carries it.
    older = [(path.name.removeprefix("Dead-Air-Refined-").removesuffix("-Update.pack"), path) for path in options.older_pack]
    make_pack(options, Archive, options.archive, options.base, older)


def module(options):
    make_pack(options, Module, options.index, options.base, [tuple(pair.split("=", 1)) for pair in options.older_pack])
    data = options.out.read_bytes()
    print(f"update_pack = {options.out.name}, {len(data)}, {hashlib.sha256(data).hexdigest()}")


def bundles(options):
    for name in options.bundle:
        source = Path(options.cache) / name
        target = Path(options.cache) / f"{name}.pack"
        sha256, size, rows = read_chunk_map(Path(options.cache) / f"{name}.chunks")
        if target.exists() and f"file {sha256} {size}" in parse_index(target):
            if options.check:
                prove(options.tool, target, [])
            continue
        if options.check:
            raise SystemExit(f"{target.name} is not in the bundle cache or describes another file")
        data = source.read_bytes()
        if len(data) != size or hashlib.sha256(data).hexdigest() != sha256:
            raise SystemExit(f"{name} is not the file its chunk map was cut from")
        writer = Writer()
        writer.file(sha256, size, [chunks_way(data, rows)])
        part = Path(str(target) + ".part")
        writer.write(part)
        prove(options.tool, part, [])
        os.replace(part, target)
        print(f"{target.name}: {target.stat().st_size} of {size} bytes")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--tool", type=Path, default=TOOL, help="GrizzlyDelta.exe")
    modes = parser.add_subparsers(required=True)
    for name, run, target in (("engine", engine, "--archive"), ("module", module, "--index")):
        mode = modes.add_parser(name)
        mode.add_argument(target, type=Path, required=True)
        mode.add_argument("--base", type=Path, action="append", default=[])
        mode.add_argument("--older-pack", type=Path if run is engine else str, action="append", default=[])
        mode.add_argument("--out", type=Path, required=True)
        mode.add_argument("--scratch", type=Path, help="where the temporary folder is made")
        mode.add_argument("--jobs", type=int, default=max(1, min(8, (os.cpu_count() or 4) // 3)))
        mode.set_defaults(run=run)
    mode = modes.add_parser("bundle")
    mode.add_argument("bundle", nargs="+")
    mode.add_argument("--cache", type=Path, required=True)
    mode.add_argument("--check", action="store_true", help="make nothing: prove the packs that are there")
    mode.set_defaults(run=bundles)
    options = parser.parse_args()
    options.run(options)


if __name__ == "__main__":
    sys.exit(main())
