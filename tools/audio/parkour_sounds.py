"""The sounds of the player who gets over an obstacle or slides: sounds\\dead_air_x64\\parkour\\*.ogg.

    python tools/audio/parkour_sounds.py <recordings dir> <GDC bundle dir> [out dir]

The recordings lie in Dead-Air-Refined_Assets\\source\\cc0\\parkour under the names they were published with, all CC0:
fifteen strains of a man by Iwan Gabovitch (opengameart.org/content/15-vocal-male-strainhurtpainjump-sounds), "Falling In
Dirt" by FocusBay (freesound.org/s/210867), "Boots Dirt Foot Slide" by Joao_Janz (freesound.org/s/504290). The breath, the
clothes and the palm are of Sonniss's GameAudioGDC bundle, part 9: "Vox Hominis" by SoundBits and "Foley T-Shirt" by
InMotionAudio, royalty free.

What the surface answers with is not here: a boot and a palm that come down sound by the pair of the materials
(object/surface_fx.h).
"""
import glob
import os
import subprocess
import sys
import wave

import numpy as np
from scipy.signal import butter, resample_poly, sosfilt, sosfiltfilt

HERE = os.path.dirname(os.path.abspath(__file__))
RECORDINGS, BUNDLE = sys.argv[1], sys.argv[2]
OUT = sys.argv[3] if len(sys.argv) > 3 else os.path.join(
    HERE, "..", "..", "packaging", "dead-air-x64", "compatibility", "gamedata", "sounds", "dead_air_x64", "parkour")
RATE = 44100
# The least and the greatest distance, the volume, the type (a sound of the actor's own) and the distance of hearing.
COMMENT = ("1", "60", "1", "0", "10")


def take(*path):
    found = glob.glob(os.path.join(*path))
    if len(found) != 1:
        sys.exit("one recording is wanted: " + os.path.join(*path))
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", found[0], "-ac", "1", "-ar", str(RATE), "-f", "f32le", "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, "<f4").astype(np.float64)


def band(x, low=None, high=None, order=2):
    if low:
        x = sosfiltfilt(butter(order, low, "hp", fs=RATE, output="sos"), x)
    if high:
        x = sosfilt(butter(order, high, "lp", fs=RATE, output="sos"), x)
    return x


def pitched(x, share):
    """Slower and lower by the share."""
    return resample_poly(x, 1000, int(round(1000 * share)))


def level(x, window=0.01):
    n = max(int(window * RATE), 1)
    return np.sqrt(np.convolve(x * x, np.ones(n) / n, "same"))


def events(x, quiet_db=-26, gap=0.08, least=0.12):
    """Where the recording sounds: (from, to) in samples."""
    loud = np.flatnonzero(level(x) > level(x).max() * 10 ** (quiet_db / 20))
    breaks = np.flatnonzero(np.diff(loud) > gap * RATE)
    starts, ends = np.r_[loud[0], loud[breaks + 1]], np.r_[loud[breaks], loud[-1]]
    return [(a, b) for a, b in zip(starts, ends) if b - a > least * RATE]


def shaped(x, loudness, rise=0.006, tail=0.05, peak=-3.0):
    """The loudness is that of the part that sounds; what still goes over the peak is bent back softly."""
    body = x[level(x) > level(x).max() * 0.18]
    x = x * 10 ** (loudness / 20) / np.sqrt((body * body).mean())
    top = 10 ** (peak / 20)
    x = np.where(np.abs(x) > top * 0.6, np.sign(x) * top * (0.6 + 0.4 * np.tanh((np.abs(x) / top - 0.6) / 0.4)), x)
    t = np.arange(len(x)) / RATE
    return x * np.clip(t / rise, 0, 1) * np.clip((t[-1] - t) / tail, 0, 1) ** 1.5


def cut(x, first, last, before=0.01, after=0.05):
    return x[max(int(first - before * RATE), 0):min(int(last + after * RATE), len(x))]


def write(name, x):
    os.makedirs(OUT, exist_ok=True)
    wav, ogg = (os.path.join(OUT, name + ext) for ext in (".wav", ".ogg"))
    with wave.open(wav, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-c:a", "libvorbis", "-q:a", "5", ogg], check=True)
    os.remove(wav)
    subprocess.run([sys.executable, os.path.join(HERE, "stamp_xray_ogg_comment.py"), ogg, *COMMENT],
                   check=True, capture_output=True)
    print(f"{name}: {len(x) / RATE:.2f} s")


def strain(number, share, loudness):
    x = pitched(band(take(RECORDINGS, "slightscream-%02d.flac" % number), 90), share)
    (first, last) = events(x)[0][0], events(x)[-1][1]
    return shaped(cut(x, first, last), loudness)


def voices():
    for i, (number, share) in enumerate(((2, 0.92), (4, 0.94), (7, 0.93), (12, 0.92), (13, 0.95)), 1):
        write(f"effort_medium_{i}", strain(number, share, -26))
    for i, (number, share) in enumerate(((5, 0.92), (10, 0.93), (15, 0.9)), 1):
        write(f"effort_hard_{i}", strain(number, share, -24))
    # In and out by turns; the way out is the louder one.
    x = band(take(BUNDLE, "SoundBits - Vox Hominis*", "HMNBrth_Panting Male 02*"), 110)
    breaths = events(x, -22, 0.05, 0.15)
    loud = [np.sqrt((x[a:b] ** 2).mean()) for a, b in breaths]
    out = [i for i in range(1, len(breaths) - 1) if loud[i] > loud[i - 1] and loud[i] > loud[i + 1]]
    for i, k in enumerate(out[:4], 1):
        write(f"effort_soft_{i}", shaped(cut(x, *breaths[k]), -31, 0.02, 0.08))
    for i, k in enumerate(out[1:3], 1):
        write(f"breath_{i}", shaped(cut(x, breaths[k][0], breaths[k + 1][1]), -32, 0.03, 0.12))


def things():
    shirt = ("InMotionAudio - Foley T-Shirt",)
    pat = band(take(BUNDLE, *shirt, "*SinglePats04*"), 50)
    for i, share in enumerate((1.0, 0.9, 1.1, 0.84), 1):
        x = pitched(pat, share)
        write(f"palm_{i}", shaped(cut(x, *events(x, -24, 0.08, 0.02)[0]), -26, 0.002, 0.08))
    moves = [cut(x, a, b) for x in (take(BUNDLE, *shirt, "*ClothMovement24*"), take(BUNDLE, *shirt, "*ClothMovement29*"))
             for a, b in events(band(x, 70), -20, 0.06, 0.15)]
    moves = sorted(moves, key=len, reverse=True)[:4]
    for i, x in enumerate(moves, 1):
        write(f"cloth_{i}", shaped(band(x, 70, 6000)[:int(0.6 * RATE)], -33, 0.03, 0.15))


def slides():
    fall = band(take(RECORDINGS, "falling_dirt.mp3"), 60)
    boot = band(take(RECORDINGS, "foot_slide.mp3"), 700)
    hit = events(fall, -14, 0.06, 0.05)[-1][0]
    drag = fall[hit + int(0.1 * RATE):]
    drag = drag[:events(drag, -30, 0.3, 0.1)[-1][1]]
    # The recording dies away; its loudness is held up, so that the game leads it by the speed.
    held = drag / np.maximum(level(drag, 0.12), level(drag, 0.12).max() * 0.12)
    grit = boot / np.maximum(level(boot, 0.12), level(boot, 0.12).max() * 0.15)
    length = int(2.6 * RATE)
    for i, (share, start) in enumerate(((1.0, 0.0), (0.93, 0.25), (1.07, 0.12)), 1):
        out = np.zeros(length)
        for source, weight, rate in ((pitched(held, share), 0.8, start), (pitched(grit, share), 0.4, start * 0.5)):
            source = source[int(rate * RATE):]
            over = int(0.25 * RATE)
            at = 0
            while at < length:
                piece = source.copy()
                ramp = np.sqrt(np.linspace(0, 1, over))
                piece[-over:] *= ramp[::-1]
                if at:
                    piece[:over] *= ramp
                n = min(len(piece), length - at)
                out[at:at + n] += piece[:n] * weight
                at += len(piece) - over
        out /= np.sqrt((out * out).mean())
        strike = pitched(fall[hit - int(0.01 * RATE):hit + int(0.3 * RATE)], share)
        out[:len(strike)] += strike / np.abs(strike).max() * 5 * np.linspace(1, 0, len(strike))
        write(f"slide_{i}", shaped(band(out, 60, 9000), -27, 0.004, 0.3))


voices()
things()
slides()
