"""Footsteps in snow, cut from recordings: sounds\\dead_air_x64\\snow\\step_actor_<n>.ogg and step_human_<n>.ogg.

    python tools/audio/snow_step_sounds.py <recordings dir> <out dir> [install]

The recordings are Corsica_S's of walking in deep snow, cut into single steps by Iwan Gabovitch, CC0 (public domain):
opengameart.org/content/41-snow-shoe-steps. They lie in Dead-Air-Refined_Assets\\source\\cc0\\snow_steps under the names
of the archive. The takes used are those that begin with the foot's strike and not with the snow giving way under it.

The rumble of the recorder goes, the crunch above it is lifted to where the game's own steps lie, and every file gets
the loudness of the game's steps on grass, so that the volume and the distances of those steps serve these too.
"""
import os
import subprocess
import sys
import wave

import numpy as np
from scipy.signal import butter, sosfilt, sosfiltfilt

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'asset_pipeline'))

SOURCE, OUT = sys.argv[1], sys.argv[2]
RATE = 44100
TAKES = (4, 6, 8, 12, 18, 39)
FLOOR = 180          # Hz, what goes below
CRUNCH = 1100        # Hz, what is lifted above
LIFT = 10 ** (6 / 20)
LOUDNESS = 10 ** (-29.5 / 20)
SILENCE = 10 ** (-20 / 20)  # of the loudest moment: where a step begins and ends
RISE, TAIL = 0.004, 0.12    # seconds

# Whose steps: the X-Ray comment of the game's steps on grass (least and greatest distance, volume, type, distance of
# hearing).
WALKERS = {
    'actor': ('0.9', '300', '0.4', '536903680', '10'),
    'human': ('0.36', '300', '1.1', '536903680', '30'),
}


def take(number):
    path = os.path.join(SOURCE, 'Corsica_S-Snow_Shoes-%02d.flac' % number)
    raw = subprocess.run(['ffmpeg', '-loglevel', 'error', '-i', path, '-ac', '1', '-ar', str(RATE), '-f', 'f32le', '-'],
                         check=True, capture_output=True).stdout
    x = np.frombuffer(raw, '<f4').astype(np.float64)
    x = sosfiltfilt(butter(1, FLOOR, 'hp', fs=RATE, output='sos'), x)
    return x + (LIFT - 1) * sosfilt(butter(1, CRUNCH, 'hp', fs=RATE, output='sos'), x)


def step(number):
    x = take(number)
    level = np.sqrt(np.convolve(x * x, np.ones(441) / 441, 'same'))
    loud = np.flatnonzero(level > level.max() * SILENCE)
    first, last = max(loud[0] - int(RISE * RATE), 0), min(loud[-1] + int(TAIL * RATE), len(x))
    body = x[loud[0]:loud[-1]]
    x = x[first:last] * LOUDNESS / np.sqrt((body * body).mean())
    t = np.arange(len(x)) / RATE
    return x * np.minimum(1, t / RISE) * np.minimum(1, (t[-1] - t) / TAIL) ** 1.5


def write(name, x, comment):
    os.makedirs(OUT, exist_ok=True)
    wav, ogg = (os.path.join(OUT, name + ext) for ext in ('.wav', '.ogg'))
    with wave.open(wav, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype('<i2').tobytes())
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', wav, '-c:a', 'libvorbis', '-q:a', '6', ogg], check=True)
    os.remove(wav)
    subprocess.run([sys.executable, os.path.join(HERE, 'stamp_xray_ogg_comment.py'), ogg, *comment],
                   check=True, capture_output=True)
    return ogg


made = [write('step_%s_%d' % (who, i), step(number), comment)
        for who, comment in WALKERS.items() for i, number in enumerate(TAKES, 1)]
if len(sys.argv) > 3 and sys.argv[3] == 'install':
    from common import install  # noqa: E402
    for ogg in made:
        install(ogg, 'sounds/dead_air_x64/snow/' + os.path.basename(ogg))
print('SOUNDS', len(made))
