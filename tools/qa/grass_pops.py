# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# What of the grass steps in or out as one walks (docs/dead-air/TEST_MATRIX.md): the frames of a still camera while only
# the point the blades' density and levels of detail are worked out from goes forward (shadow_motion.lua,
# qa_motion_cmd = "r__dbg_grass_eye"). Every change is the grass's own; a pop is five pixels and more that change by more
# than 18 of 255 in one step.
#   python grass_pops.py <capture folder> ...
import glob
import sys

import cv2
import numpy as np

STEP, AREA, BANDS = 18, 5, 8

for folder in sys.argv[1:]:
    names = sorted(glob.glob(folder + '/*.jpg'))
    last, rows, spots, heat = None, [], [], None
    for name in names:
        frame = cv2.imread(name).astype(np.int16)
        if last is not None:
            moved = (np.abs(frame - last).max(axis=2) > STEP).astype(np.uint8)
            _, _, stats, centre = cv2.connectedComponentsWithStats(moved, connectivity=8)
            big = stats[1:, 4] >= AREA
            rows.append(np.histogram(centre[1:, 1][big], bins=BANDS, range=(0, frame.shape[0]))[0])
            spots += [(int(a), len(rows), int(c[0]), int(c[1])) for a, c in zip(stats[1:, 4][big], centre[1:][big])]
            heat = moved if heat is None else heat + moved
        last = frame
    rows = np.array(rows)
    print('%s: %d steps, pops a step %.1f (at most %d), by the height of the picture %s' % (folder[-8:], len(rows),
        rows.sum(axis=1).mean(), rows.sum(axis=1).max(), np.round(rows.mean(axis=0), 1)))
    print('  the largest (pixels, step, x, y):', sorted(spots, reverse=True)[:6])
    cv2.imwrite(folder.rstrip('/\\') + '_pops.png', np.clip(heat.astype(np.int32) * 60, 0, 255).astype(np.uint8))
