# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Mean brightness of every frame of an r__capture folder, and the frames where it jumps.

A light, an exposure or a history target that flips between frames shows as a step of the frame's mean
brightness that the next frame takes back. Prints one line per frame (index, mean of the whole frame and of a
3x3 grid's darkest and brightest cells) and the jumps over the threshold.

    python tools/qa/frame_flips.py <capture folder> [--threshold 0.04]
"""
import argparse
import pathlib
import sys

from PIL import Image, ImageStat


def cells(image):
    w, h = image.size
    out = []
    for gy in range(3):
        for gx in range(3):
            box = (gx * w // 3, gy * h // 3, (gx + 1) * w // 3, (gy + 1) * h // 3)
            out.append(ImageStat.Stat(image.crop(box)).mean[0] / 255.0)
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder")
    parser.add_argument("--threshold", type=float, default=0.04)
    args = parser.parse_args()
    frames = sorted(p for p in pathlib.Path(args.folder).iterdir() if p.suffix.lower() in (".jpg", ".png", ".tga"))
    if not frames:
        sys.exit("no frames in " + args.folder)
    rows = []
    for path in frames:
        with Image.open(path) as image:
            grey = image.convert("L").resize((480, 270))
        rows.append((path.name, ImageStat.Stat(grey).mean[0] / 255.0, cells(grey)))
    jumps = 0
    for i, (name, mean, grid) in enumerate(rows):
        step = 0.0
        if i:
            step = max(abs(a - b) for a, b in zip(grid, rows[i - 1][2]))
        mark = " <-- jump" if step > args.threshold else ""
        jumps += bool(mark)
        print(f"{i:3d} {name} mean {mean:.3f} cells {min(grid):.3f}..{max(grid):.3f} step {step:.3f}{mark}")
    print(f"{len(rows)} frames, {jumps} jump(s) over {args.threshold}")


if __name__ == "__main__":
    main()
