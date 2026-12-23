"""The whine of a bullet that bounced off, cut from recordings: sounds\\dead_air_x64\\ricochet\\ricochet_<n>.ogg.

    python tools/audio/ricochet_sounds.py <recordings dir> <out dir> [install]

The recordings are cedarstudios' of real shooting outdoors, CC0 (public domain): freesound.org/s/148840 (ricochet),
148827 (.22 ricochet) and 148833 (.38 targetside with ricochet), <id>.ogg each. The recordings lie in
Dead-Air-Refined_Assets\\source\\cc0\\ricochet. A cut begins at the strike; the boom of the shot that is still in the
air goes with everything below the whistle, and the strike itself is held down: the material has a hit sound of its own.
Every file is normalized to -8 dB of peak like every sound of the project.
"""
import os
import subprocess
import sys
import wave

import numpy as np
from scipy.signal import butter, sosfiltfilt

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'asset_pipeline'))

SOURCE, OUT = sys.argv[1], sys.argv[2]
RATE = 44100

# recording, the strike and the end (seconds), rise of the cut (seconds), length of the held-down strike,
# what goes below (Hz)
CUTS = [
    (148840, 0.022, 0.262, 0.002, 0.030, 950),
    (148840, 0.440, 0.840, 0.002, 0.030, 950),
    (148840, 1.424, 1.770, 0.002, 0.030, 950),
    (148827, 0.420, 0.950, 0.002, 0.035, 950),
    (148827, 5.300, 5.740, 0.002, 0.035, 950),
    (148833, 4.360, 5.850, 0.060, 0.000, 1400),
]


def recording(number):
    raw = subprocess.run(['ffmpeg', '-loglevel', 'error', '-i', os.path.join(SOURCE, '%d.ogg' % number), '-af',
                          'afftdn=nr=14:nf=-45', '-ac', '1', '-ar', str(RATE), '-f', 'f32le', '-'],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, '<f4').astype(np.float64)


def cut(number, start, end, rise, strike, floor):
    x = recording(number)
    x = sosfiltfilt(butter(3, floor, 'hp', fs=RATE, output='sos'), x)[int(start * RATE):int(end * RATE)]
    t = np.arange(len(x)) / RATE
    if strike:
        x = x * np.interp(t, [0, strike, strike * 1.8], [0.25, 0.25, 1.0])
    left = t[-1] - t
    x = x * np.minimum(1, t / rise) * np.minimum(1, left / (0.45 * t[-1])) ** 1.5
    return x / np.abs(x).max() * 10 ** (-8 / 20)


def write(name, x):
    os.makedirs(OUT, exist_ok=True)
    wav, ogg = (os.path.join(OUT, name + ext) for ext in ('.wav', '.ogg'))
    with wave.open(wav, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((x * 32767).astype('<i2').tobytes())
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', wav, '-c:a', 'libvorbis', '-q:a', '6', ogg], check=True)
    os.remove(wav)
    subprocess.run([sys.executable, os.path.join(HERE, 'stamp_xray_ogg_comment.py'), ogg, '2', '80', '0.8', '0', '50'],
                   check=True, capture_output=True)
    return ogg


made = [write('ricochet_%d' % i, cut(*piece)) for i, piece in enumerate(CUTS, 1)]
if len(sys.argv) > 3 and sys.argv[3] == 'install':
    from common import install  # noqa: E402
    for ogg in made:
        install(ogg, 'sounds/dead_air_x64/ricochet/' + os.path.basename(ogg))
print('SOUNDS', len(made))
