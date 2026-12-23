"""The whine of a bullet that bounced off, synthesized: sounds\\dead_air_x64\\ricochet\\ricochet_<n>.ogg.

    python tools/audio/ricochet_sounds.py <out dir> [install]

A bullet leaves the wall deformed and tumbling. Each turn of it beats the air once, so the tone is a whistle whose
pitch and loudness flutter at the rate of the tumble; the flight away from the listener and the lost speed bend it
down. In front of it stands the click of the blow itself, kept quiet: the material has a hit sound of its own.
Every file is normalized to -8 dB of peak like every sound of the project.
"""
import os
import subprocess
import sys
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'asset_pipeline'))

OUT = sys.argv[1]
RATE = 44100
rng = np.random.default_rng(2312)

# seconds, pitch at the wall and at the end (Hz), turns a second at the wall and at the end, share of hiss
SHAPES = [
    (0.95, 3900, 1500, 78, 34, 0.30),
    (0.70, 4700, 2100, 96, 52, 0.22),
    (1.15, 3100, 1150, 58, 24, 0.38),
    (0.60, 5200, 2700, 120, 70, 0.25),
    (0.85, 2700, 1300, 46, 30, 0.45),
    (1.05, 4300, 1250, 88, 28, 0.28),
]


def narrow(noise, freq, width):
    """Noise through a resonator that follows `freq`: the breath around the whistle."""
    out = np.zeros_like(noise)
    y1 = y2 = 0.0
    r = np.exp(-np.pi * width / RATE)
    c = 2 * r * np.cos(2 * np.pi * freq / RATE)
    for i, x in enumerate(noise):
        y = (1 - r) * x + c[i] * y1 - r * r * y2
        out[i] = y
        y1, y2 = y, y1
    return out


def ricochet(length, f0, f1, spin0, spin1, hiss):
    n = int(length * RATE)
    t = np.arange(n) / RATE
    fall = 1 - np.exp(-t / (0.45 * length))
    fall /= fall[-1]
    spin = spin0 + (spin1 - spin0) * fall
    turn = 2 * np.pi * np.cumsum(spin) / RATE + rng.uniform(0, 2 * np.pi)
    wander = np.interp(t, np.linspace(0, length, 9), rng.normal(0, 0.012, 9))
    pitch = (f0 + (f1 - f0) * fall) * (1 + 0.045 * np.sin(turn) + 0.02 * np.sin(2 * turn + 1.1) + wander)
    phase = 2 * np.pi * np.cumsum(pitch) / RATE
    tone = np.sin(phase) + 0.28 * np.sin(2 * phase + 0.7) + 0.10 * np.sin(3 * phase)
    flutter = 0.62 + 0.38 * np.sin(turn + 0.6)
    breath = narrow(rng.standard_normal(n), pitch, 420)
    breath /= np.abs(breath).max()
    env = (1 - np.exp(-t / 0.004)) * np.exp(-t / (0.33 * length))
    x = (tone * (1 - hiss) + 2.2 * breath * hiss) * flutter * env
    k = int(0.006 * RATE)
    x[:k] += rng.standard_normal(k) * np.exp(-np.arange(k) / (0.0012 * RATE)) * 0.35
    fade = int(0.04 * RATE)
    x[-fade:] *= np.linspace(1, 0, fade)
    return x / np.abs(x).max() * 10 ** (-8 / 20)


def write(name, x):
    os.makedirs(OUT, exist_ok=True)
    wav, ogg = (os.path.join(OUT, name + ext) for ext in ('.wav', '.ogg'))
    with wave.open(wav, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((x * 32767).astype('<i2').tobytes())
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', wav, '-c:a', 'libvorbis', '-q:a', '5', ogg], check=True)
    os.remove(wav)
    subprocess.run([sys.executable, os.path.join(HERE, 'stamp_xray_ogg_comment.py'), ogg, '2', '80', '0.8', '0', '50'],
                   check=True, capture_output=True)
    return ogg


made = [write('ricochet_%d' % i, ricochet(*shape)) for i, shape in enumerate(SHAPES, 1)]
if len(sys.argv) > 2 and sys.argv[2] == 'install':
    from common import install  # noqa: E402
    for ogg in made:
        install(ogg, 'sounds/dead_air_x64/ricochet/' + os.path.basename(ogg))
print('SOUNDS', len(made))
