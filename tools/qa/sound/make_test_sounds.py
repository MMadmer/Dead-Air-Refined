# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The test signals of the sound engine's offline check (docs/dead-air/SOUND.md), written to src/tests/data/sound.

    python tools/qa/sound/make_test_sounds.py [--ffmpeg <ffmpeg>]

Each is an Ogg Vorbis file whose comment holds the parameters the game reads: the least and the greatest distance, the
volume, the type for the NPCs and how far they hear it.
"""
import argparse
import math
import pathlib
import random
import struct
import subprocess

RATE = 44100
FOLDER = pathlib.Path(__file__).resolve().parents[3] / "src" / "tests" / "data" / "sound"


def sine(seconds, hz, level):
    amplitude = 10 ** (level / 20) * math.sqrt(2)
    count = int(seconds * RATE)
    edge = RATE // 200
    return [amplitude * math.sin(2 * math.pi * hz * i / RATE) * min(1, i / edge, (count - 1 - i) / edge)
            for i in range(count)]


def noise(seconds, level, seed):
    dice = random.Random(seed)
    amplitude = 10 ** (level / 20)
    return [max(-1.0, min(1.0, dice.gauss(0, amplitude))) for _ in range(int(seconds * RATE))]


def cut_wave(seconds, hz, level):
    """A tone that begins and ends in the middle of its wave: a click at either end, and another where it is repeated."""
    amplitude = 10 ** (level / 20) * math.sqrt(2)
    return [amplitude * math.cos(2 * math.pi * hz * i / RATE) for i in range(int(seconds * RATE))]


def broken(samples, frames, seed):
    """What an editor leaves at the ends of a recording: a few frames far over the full scale."""
    dice = random.Random(seed)
    burst = [dice.choice((-3.0, 3.0)) for _ in range(2 * frames)]
    return burst[:frames] + samples[frames:-frames] + burst[frames:]


def silence(seconds):
    return [0.0] * int(seconds * RATE)


def crc_table():
    table = []
    for i in range(256):
        r = i << 24
        for _ in range(8):
            r = (r << 1) ^ 0x04C11DB7 if r & 0x80000000 else r << 1
        table.append(r & 0xFFFFFFFF)
    return table


CRC = crc_table()


def checksum(page):
    r = 0
    for byte in page:
        r = ((r << 8) & 0xFFFFFFFF) ^ CRC[(r >> 24) ^ byte]
    return r


def pages(data):
    at = 0
    while at < len(data):
        assert data[at:at + 4] == b"OggS"
        count = data[at + 26]
        lacing = data[at + 27:at + 27 + count]
        size = 27 + count + sum(lacing)
        yield data[at:at + 27], lacing, data[at + 27 + count:at + size]
        at += size


def paged(head, sequence, packets):
    lacing, body = bytearray(), b""
    for packet in packets:
        lacing += b"\xff" * (len(packet) // 255) + bytes([len(packet) % 255])
        body += packet
    assert len(lacing) < 256
    page = bytearray(head[:18] + struct.pack("<IIB", sequence, 0, len(lacing)) + lacing + body)
    page[22:26] = struct.pack("<I", checksum(page))
    return bytes(page)


def with_comment(data, blob):
    """The same stream with `blob` as its only comment."""
    listed = list(pages(data))
    packets, packet, used = [], b"", 1
    while len(packets) < 2:
        _, lacing, body = listed[used]
        at = 0
        for size in lacing:
            packet += body[at:at + size]
            at += size
            if size < 255:
                packets.append(packet)
                packet = b""
        used += 1
    vendor = b"Grizzly"
    comment = b"\x03vorbis" + struct.pack("<I", len(vendor)) + vendor + struct.pack("<II", 1, len(blob)) + blob + b"\x01"
    out = paged(listed[0][0], 0, [b"".join([listed[0][2]])])
    out += paged(listed[1][0], 1, [comment, packets[1]])
    for sequence, (head, lacing, body) in enumerate(listed[used:], 2):
        page = bytearray(head[:18] + struct.pack("<II", sequence, 0) + head[26:27] + lacing + body)
        page[22:26] = struct.pack("<I", checksum(page))
        out += bytes(page)
    return out


def write(ffmpeg, name, channels, near=1.0, far=100.0, volume=1.0, kind=0, heard=50.0):
    samples = struct.pack(f"<{len(channels) * len(channels[0])}f", *(v for frame in zip(*channels) for v in frame))
    encoded = subprocess.run(
        [ffmpeg, "-v", "error", "-f", "f32le", "-ar", str(RATE), "-ac", str(len(channels)), "-i", "-", "-c:a", "libvorbis",
         "-q:a", "5", "-fflags", "+bitexact", "-flags:a", "+bitexact", "-serial_offset", "0", "-f", "ogg", "-"],
        input=samples, stdout=subprocess.PIPE, check=True).stdout
    blob = struct.pack("<IfffIf", 3, near, far, volume, kind, heard)
    path = FOLDER / f"{name}.ogg"
    path.write_bytes(with_comment(encoded, blob))
    print(f"{path.name}: {path.stat().st_size} bytes, {len(channels[0]) / RATE:.2f} s")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ffmpeg", default="ffmpeg")
    ffmpeg = parser.parse_args().ffmpeg
    FOLDER.mkdir(parents=True, exist_ok=True)
    write(ffmpeg, "tone", [sine(1, 1000, -20)])
    write(ffmpeg, "tone_long", [sine(5, 1000, -20)])
    write(ffmpeg, "noise", [noise(2, -20, 1)])
    write(ffmpeg, "burst", [noise(.05, -12, 2) + silence(.05)])
    write(ffmpeg, "tail", [sine(.5, 2000, -20)])
    write(ffmpeg, "stereo", [sine(1, 500, -20), sine(1, 2000, -20)])
    write(ffmpeg, "stereo_long", [sine(5, 500, -20), sine(5, 2000, -20)])
    write(ffmpeg, "left", [sine(1, 1000, -20), silence(1)])
    write(ffmpeg, "cut_wave", [cut_wave(1.3, 437.3, -20)])
    write(ffmpeg, "broken", [broken(sine(1, 1000, -20), 40, 3)])


if __name__ == "__main__":
    main()
