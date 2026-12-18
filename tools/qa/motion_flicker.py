# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What flashes for a frame while the player walks, from a run of tools/qa/water/shadow_motion.lua.

Every part of the plan walked the same path by the same steps, and the last part is the reference: it draws without what
is being tested (the trees and their shadows with `r__dbg_trees 512`). The mean difference of a part's frame from the
reference's, taken over the ground (the lower half), changes smoothly along the path; a frame that leaves the line
between its two neighbours is one the player saw flash. One line a part: the frames off that line by more than the
threshold, in levels of 255, and the largest. The exit code is 1 when there is one. --maps writes the picture of every
part's worst frame: grey is no change, dark is light that went for that frame, bright is light that came.

    python tools/qa/motion_flicker.py <run folder> [--threshold 1] [--maps <folder>]
"""
import argparse
import pathlib
import re
import sys

import cv2
import numpy as np


def load(path):
    small = cv2.resize(cv2.imread(str(path), cv2.IMREAD_GRAYSCALE), (640, 360), interpolation=cv2.INTER_AREA)
    return cv2.GaussianBlur(small.astype(np.float32), (0, 0), 3)


def off_the_line(values):
    """How far every value stands off the line between its neighbours; 0 for the first and the last."""
    return np.pad(values[1:-1] - (values[:-2] + values[2:]) / 2, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('run', type=pathlib.Path)
    parser.add_argument('--threshold', type=float, default=1.0)
    parser.add_argument('--maps', type=pathlib.Path)
    args = parser.parse_args()
    log = (args.run / 'log.txt').read_text(encoding='cp1251', errors='replace')
    labels = re.findall(r'\[qa\] motion part (\S+)', log)
    walks = sorted(p for p in args.run.iterdir() if p.is_dir() and p.name.startswith('capture_'))
    if len(labels) < 2 or len(walks) != len(labels):
        raise SystemExit(f'{len(labels)} parts in the log, {len(walks)} walks: a part and its reference are needed')
    parts = [[load(f) for f in sorted(walk.glob('*.jpg'))] for walk in walks]
    reference = parts.pop()
    flashes = False
    for label, frames in zip(labels, parts):
        count = min(len(frames), len(reference))
        difference = [frames[k] - reference[k] for k in range(count)]
        jump = off_the_line(np.array([d[180:].mean() for d in difference]))
        worst = int(np.abs(jump).argmax())
        found = [f'{k} ({jump[k]:+.2f})' for k in np.flatnonzero(np.abs(jump) > args.threshold)]
        flashes |= bool(found)
        print(f'{label:12} {count} frames, worst {worst} ({jump[worst]:+.2f}), flashes: {", ".join(found) or "none"}')
        if args.maps:
            args.maps.mkdir(parents=True, exist_ok=True)
            change = difference[worst] - (difference[worst - 1] + difference[worst + 1]) / 2
            cv2.imwrite(str(args.maps / f'{label}.png'), np.clip(128 + change * 4, 0, 255).astype(np.uint8))
    sys.exit(1 if flashes else 0)


if __name__ == '__main__':
    main()
