# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What a release is made of, the same for one commit whenever it is made (docs/dead-air/AUTO_UPDATE.md, "Repeatable releases").

    python tools/package/release.py stamp <file> ...          the time of the release on files that go into an installer
    python tools/package/release.py payload <folder>          its update-manifest.txt, and that time on all of its files
    python tools/package/release.py zip <folder> <archive>    the payload as the archive for a manual installation
    python tools/package/release.py linux <folder> <programs> <archive>
                                                              the package for Linux: the payload with the programs built there,
                                                              and beside it the archive the game there updates itself out of
    python tools/package/release.py profile                   the profile of the Release program is the committed one
    python tools/package/release.py programs <program> ...    programs that run alone import no library of the compiler
    python tools/package/release.py symbols <program> ...     programs and their .pdb, kept in artifacts/symbols
    python tools/package/release.py record <json> <asset> ... --payload <folder>
                                                              what it was made from and the hash of all it holds

The time of a release is the time of its commit: another release has another one, by which an installation tells a file that
changed. With changes that are no commit it is the present time, and the record names them.
"""
import argparse
import functools
import gzip
import hashlib
import io
import json
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import time
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import elf  # noqa: E402
import pe  # noqa: E402

STORE = ROOT / "artifacts/symbols"
MANIFEST = "update-manifest.txt"
# Where what ships comes from.
SOURCES = ("CMakeLists.txt", "CMakePresets.json", "cmake", "src", "Externals", "sdk", "res", "packaging", "addons", "tools/build")


def git(*arguments):
    return subprocess.run(["git", "-c", "core.quotepath=off", *arguments], cwd=ROOT, capture_output=True, encoding="utf-8",
                          check=True).stdout


def version():
    header = (ROOT / "src/xrCore/ProductVersion.h").read_text("utf-8")
    return re.search(r'(?m)^#define\s+DAR_VERSION_STRING\s+"(\d+\.\d+\.\d+)"', header)[1]


@functools.lru_cache(None)
def changed():
    """What differs from the commit among the sources of the release."""
    return [line[3:] for line in git("status", "--porcelain", "--", *SOURCES).splitlines()]


@functools.lru_cache(None)
def moment():
    return int(time.time() if changed() else git("log", "-1", "--format=%ct"))


def digest(path):
    found = hashlib.sha256()
    with open(path, "rb") as file:
        while part := file.read(1 << 20):
            found.update(part)
    return found.hexdigest()


def files_of(folder):
    return sorted((path.relative_to(folder).as_posix(), path) for path in folder.rglob("*") if path.is_file())


def stamp(paths):
    for path in paths:
        os.utime(path, (moment(), moment()))


def payload(options):
    held = {name: path for name, path in files_of(options.folder) if name != MANIFEST}
    (options.folder / MANIFEST).write_text(rows_of(held), "utf-8", newline="\n")
    stamp(path for _, path in files_of(options.folder))
    print(f"payload: {len(held)} files")


def opened(source):
    """What a package holds is a file, or bytes that lie nowhere."""
    return io.BytesIO(source) if isinstance(source, bytes) else open(source, "rb")


def rows_of(held):
    """The manifest of an archive: what every file of it hashes to."""
    def row(name, source):
        size = len(source) if isinstance(source, bytes) else source.stat().st_size
        return f"{hashlib.sha256(source).hexdigest() if isinstance(source, bytes) else digest(source)}\t{size}\t{name}\n"
    return f"schema=dead-air-refined.update/1\nversion={version()}\n{''.join(row(name, held[name]) for name in sorted(held))}"


def write_zip(target, held):
    """`held` is what lies under each name; a name with a slash at its end is a folder."""
    part = target.with_name(target.name + ".part")
    when = time.gmtime(moment())[:6]
    with zipfile.ZipFile(part, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as made:
        for name in sorted(held):
            entry = zipfile.ZipInfo(name, when)
            entry.create_system = 0
            entry.external_attr = 0x10 if name.endswith("/") else 0x20
            if name.endswith("/"):
                made.writestr(entry, b"")
                continue
            entry.compress_type = zipfile.ZIP_DEFLATED
            with opened(held[name]) as source:
                entry.file_size = source.seek(0, os.SEEK_END)
                source.seek(0)
                with made.open(entry, "w") as written:
                    shutil.copyfileobj(source, written, 1 << 20)
    os.replace(part, target)
    print(f"{target.name}: {len(held)} entries, {target.stat().st_size} bytes")


def archive(options):
    write_zip(options.archive, {path.relative_to(options.folder).as_posix() + "/" * path.is_dir(): path for path in options.folder.rglob("*")})


def picture(icon):
    """The largest picture of an icon as a PNG, which the menus of Linux show."""
    data = icon.read_bytes()
    entries = (struct.unpack_from("<4B2H2I", data, 6 + 16 * index) for index in range(struct.unpack_from("<3H", data)[2]))
    width, height, _, _, _, bits, _, start = max((entry for entry in entries if entry[5] == 32), key=lambda entry: entry[0])
    start += struct.unpack_from("<I", data, start)[0]
    rows = bytearray()
    for row in reversed(range(height)):
        line = data[start + row * width * bits // 8:][:width * 4]
        rows += b"\0" + b"".join(line[at + 2:at + 3] + line[at + 1:at + 2] + line[at:at + 1] + line[at + 3:at + 4]
                                 for at in range(0, len(line), 4))

    def chunk(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))


def debug_of(identity):
    """Where the store has the symbols of a program of Linux, as its debuggers look for them."""
    return STORE / ".build-id" / identity[:2] / f"{identity[2:]}.debug"


def keep_debug(program):
    symbols, identity = program.with_name(program.name + ".debug"), elf.build_id(program)
    if not identity or not symbols.is_file() or elf.build_id(symbols) != identity:
        raise SystemExit(f"{symbols} does not hold the symbols of {program.name}")
    if not (target := debug_of(identity)).is_file():
        target.parent.mkdir(parents=True, exist_ok=True)
        part = target.with_name(target.name + ".part")
        shutil.copyfile(symbols, part)
        os.replace(part, target)


def linux(options):
    """What the two systems share comes from the payload; what only Windows runs or reads stays out of it. The package installs
    the game, and the archive beside it, of the files as they lie in an installation, is what the game updates itself out of."""
    top = f"Dead-Air-Refined-{version()}-Linux"
    if options.archive.name != f"{top}.tar.gz":
        raise SystemExit(f"The package is {top}.tar.gz")
    here = ROOT / "packaging/dead-air-x64"
    held = {f"files/{name}": path for name, path in files_of(options.folder)
            if path.suffix not in (".exe", ".dll") and name not in (MANIFEST, ".dead-air-x64/runtime-files.txt")}
    dlss, = options.programs.glob("libnvidia-ngx-dlss.so.*")
    programs = {f"files/{name}": options.programs / name for name in ("xrEngine", "libxrVoxel.so", "libdxcompiler.so", dlss.name)}
    programs["dead-air-setup"] = options.programs / "dead-air-setup"
    held |= programs | {"game-files.txt": options.game_files, "README.txt": here / "linux/README.txt"}
    held["files/ThirdPartyLicenses.txt"] = options.programs / "ThirdPartyLicenses.txt"
    held["files/.dead-air-x64/port-version.txt"] = f"{version()}\n".encode()
    held["files/.dead-air-x64/dead-air-refined.png"] = picture(ROOT / "src/xr_3da/Platform/Windows/stalker_cop.ico")
    listed = "files/.dead-air-x64/linux-files.txt"
    laid = sorted(name.removeprefix("files/") for name in (*held, listed) if name.startswith("files/") or name == "dead-air-setup")
    held[listed] = "".join(f"{name}\n" for name in laid).encode()
    for path in programs.values():
        if not elf.is_program(path):
            raise SystemExit(f"{path} is no program of Linux")
        # (The compiler of the shaders and DLSS come built.)
        if path.name not in ("libdxcompiler.so", dlss.name):
            keep_debug(path)

    part = options.archive.with_name(options.archive.name + ".part")
    with (open(part, "wb") as raw, gzip.GzipFile("", "wb", 6, raw, moment()) as packed,
          tarfile.open(fileobj=packed, mode="w", format=tarfile.PAX_FORMAT) as made):
        for name in sorted(held):
            entry = tarfile.TarInfo(f"{top}/{name}")
            entry.mtime = moment()
            entry.mode = 0o755 if name in programs else 0o644
            with opened(held[name]) as source:
                entry.size = source.seek(0, os.SEEK_END)
                source.seek(0)
                made.addfile(entry, source)
    os.replace(part, options.archive)
    print(f"{options.archive.name}: {len(held)} files, {options.archive.stat().st_size} bytes")

    files = {name: held[f"files/{name}" if f"files/{name}" in held else name] for name in laid}
    write_zip(options.archive.with_name(f"{top}-Update.zip"), files | {MANIFEST: rows_of(files).encode()})


@functools.lru_cache(None)
def profile():
    """The hash of the profile the Release program is laid out by, which is the one the commit names."""
    named = re.search(r"(?m)^sha256 = ([0-9a-f]{64})$", (ROOT / "tools/build/profile.txt").read_text("utf-8"))[1]
    made = ROOT / "build/profile/xrEngine.pgd"
    if not made.is_file():
        raise SystemExit(f"There is no {made}: the program is laid out as the compiler guesses. Run tools/build/train_profile.ps1")
    if digest(made) != named:
        raise SystemExit(f"{made} is not the profile tools/build/profile.txt names: commit the one, or bring the other")
    return named


def programs(options):
    for path in options.program:
        program = pe.Program(path)
        if said := sorted(name for name in program.imports() if re.match(r"(?i)(vcruntime|msvcp|concrt|vccorlib|ucrtbase|api-ms-win-crt)", name)):
            raise SystemExit(f"{path.name} does not start without {', '.join(said)}, which a temporary folder does not have")
        if (said := program.version_string("FileVersion")) != version():
            raise SystemExit(f"{path.name} is {said}, and the release is {version()}: build it again")


def kept(program):
    """Where the store has a program and its symbols, as symbol servers lay them out."""
    name, identity, age = program.symbols()
    return (STORE / program.path.name / f"{program.stamp:08X}{program.image_size:x}" / program.path.name,
            STORE / name / f"{identity.hex.upper()}{age:x}" / name)


def symbols(options):
    for path in options.program:
        program = pe.Program(path)
        if not (said := program.symbols()):
            raise SystemExit(f"{path} names no .pdb")
        pdb = path.with_name(said[0])
        if not pdb.is_file() or pe.pdb_identity(pdb) != said[1]:
            raise SystemExit(f"{pdb} does not hold the symbols of {path.name}")
        for source, target in zip((path, pdb), kept(program)):
            if not target.is_file():
                target.parent.mkdir(parents=True, exist_ok=True)
                part = target.with_name(target.name + ".part")
                shutil.copyfile(source, part)
                os.replace(part, target)
        print(f"{path.name}: symbols {said[1]}")


def toolset():
    """The compiler the programs were built with, as CMake found it."""
    for found in sorted((ROOT / "build/ninja-x64/CMakeFiles").glob("*/CMakeCXXCompiler.cmake"), key=os.path.getmtime, reverse=True):
        compiler = re.search(r'set\(CMAKE_CXX_COMPILER_VERSION "([^"]+)"\)', found.read_text("utf-8", "replace"))
        resources = (found.parent / "CMakeRCCompiler.cmake").read_text("utf-8", "replace")
        kit = re.search(r"/(\d+\.\d+\.\d+\.\d+)/x64/", resources)
        return {"cmake": found.parent.name, "compiler": compiler and compiler[1], "windows_sdk": kit and kit[1]}
    raise SystemExit("build/ninja-x64 does not say which compiler built the programs")


def record(options):
    held = {name: digest(path) for name, path in files_of(options.payload)}
    programs = {}
    for name in held:
        if name.lower().endswith((".exe", ".dll")) and (options.programs / name).is_file():
            program = pe.Program(options.payload / name)
            if (said := program.symbols()) and (options.programs / said[0]).is_file():
                if not all(path.is_file() for path in kept(program)):
                    raise SystemExit(f"the symbols of {name} are not in {STORE}")
                programs[name] = {"pdb": said[0], "identity": f"{said[1].hex.upper()}{said[2]:x}", "sha256": digest(kept(program)[1])}
    said = {
        "schema": "dead-air-refined.release/1",
        "version": version(),
        "commit": git("rev-parse", "HEAD").strip(),
        "changed": changed(),
        "submodules": {row.split()[1]: row.split()[0].lstrip("+-U") for row in git("submodule", "status", "--recursive").splitlines()},
        "toolset": toolset(),
        "profile": profile(),
        "tools": {"python": platform.python_version(), "zlib": zlib.ZLIB_RUNTIME_VERSION},
        "assets": {path.name: {"size": path.stat().st_size, "sha256": digest(path)} for path in sorted(options.asset)},
        "payload": held,
        "symbols": programs,
    }
    options.json.write_text(json.dumps(said, indent=1, ensure_ascii=False) + "\n", "utf-8", newline="\n")
    print(f"{options.json.name}: {said['commit'][:10]}, {len(held)} files, {len(programs)} programs of our own")
    if said["changed"]:
        print(f"NOT A RELEASE: {len(said['changed'])} file(s) differ from the commit, {said['changed'][0]} first")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    modes = parser.add_subparsers(required=True)
    mode = modes.add_parser("stamp")
    mode.add_argument("file", type=Path, nargs="+")
    mode.set_defaults(run=lambda options: stamp(options.file))
    mode = modes.add_parser("payload")
    mode.add_argument("folder", type=Path)
    mode.set_defaults(run=payload)
    mode = modes.add_parser("zip")
    mode.add_argument("folder", type=Path)
    mode.add_argument("archive", type=Path)
    mode.set_defaults(run=archive)
    mode = modes.add_parser("linux")
    mode.add_argument("folder", type=Path)
    mode.add_argument("programs", type=Path)
    mode.add_argument("archive", type=Path)
    mode.add_argument("--game-files", type=Path, default=ROOT / "packaging/dead-air-x64/content/game-files.txt")
    mode.set_defaults(run=linux)
    modes.add_parser("profile").set_defaults(run=lambda options: profile())
    for name, run in (("programs", programs), ("symbols", symbols)):
        mode = modes.add_parser(name)
        mode.add_argument("program", type=Path, nargs="+")
        mode.set_defaults(run=run)
    mode = modes.add_parser("record")
    mode.add_argument("json", type=Path)
    mode.add_argument("asset", type=Path, nargs="*")
    mode.add_argument("--payload", type=Path, required=True)
    mode.add_argument("--programs", type=Path, default=ROOT / "bin/x64/Release", help="where the programs were built")
    mode.set_defaults(run=record)
    options = parser.parse_args()
    options.run(options)


if __name__ == "__main__":
    sys.exit(main())
