"""The shrubs' habits and the recipes made from them (README.md, "Shrubs").

    python -I shrub_habits.py <work dir> [--only <species or model>,...] [--jobs 12] [--out <dir>]

A shrub is a stool: stems that stand side by side on one root crown, each with limbs, the limbs with twigs, the twigs with
their leaves. `SPECIES` says how a species does it and `SIZES` the bushes it is modelled as - the height, the width, the
height its foliage starts at, the diameter of a stem at its foot (m) and the number of stems, a real bush's of the Kyiv
Polesie (docs/dead-air/SHRUB_DATA.md, the photograph packs). The recipe of a model is fitted as a tree's is (`habits.py`):
built, measured and corrected until the bush has its measures, then kept in `recipes/<model>.json`.
"""
import argparse
import concurrent.futures
import json
import math
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import build_st  # noqa: E402
import st9_mesh  # noqa: E402
from habits import CLUMPED, FOOT, GOLDEN, OAK, leaf_of, leaves  # noqa: E402

# A habit:
#   lean      the stems' angle off the vertical, degrees: of one in the middle of the stool and of one at its rim
#   bow       the stems' bend: + out and down (a cane bows over under its own weight), - up; where along the stem it acts
#   waist     the height its crown is widest at, as a share of the bush's: the stems end on that outline, a dome to the ground
#             (0.2), a round crown (0.5); tip: how the crown closes over it (2.3 a dome, 1.5 a pointed column)
#   rim       canes, which bow over and end where they end: the rim's over the middle's, in length (no waist)
#   limbs     the limbs of a stem, and how many stand at one node (2: opposite, each pair across the last)
#   angle     their angle off the stem at its foot and at its top; env: their length along the stem; first: where they start
#   reach     the length of a limb over its stem's at the least (`reach_of`: long enough to close the crown between the stems);
#             lift: their bend (- up)
#   boughs    an order more between the limbs and the twigs (a shrub that grows into a small tree): their number a limb
#   twig      the twigs' length (m) and how far they hang; twigs: their number a limb
#   crook     how crooked the wood is (an oak is 1)
#   pair      the leaves stand opposite; node: the length between two leaves of a twig (m)
#   full      the share of the bush's body its leaves hide from the side; grow: the longest a leaf may be over the real one's
#   thorns    what bears them, their number a metre and their length (m)
#   bare      the share of a stem that bears no leaf of its own (canes are leafy along their length)
#   rich      the wood and the leaves it is allowed over the others' (an evergreen clothed from the ground)
#   leader    one stem that its limbs make the width of; skin: the species whose bark and leaves it wears, when not its own
#   young     the stool's young shoots over its stems in number: they stand round it, leafy from the ground
VASE = [[0, 0.8], [0.35, 1], [0.7, 0.85], [1, 0.45]]
# A limb forks off its stem and runs on beside it to the crown's outline: the lower it starts the longer it is. So a bush
# closes into one mound; with limbs as long all along (VASE) each stem is a plume of its own.
FORK = [[0, 1], [0.3, 0.8], [0.6, 0.5], [1, 0.16]]
SPECIES = {
    # The grey willow: a dome as broad as it is high or broader, its rim's stems lying out, dense to the ground.
    "sal_cin": dict(lean=(6, 76), waist=0.22, bow=(-0.02, [[0, 0.5], [1, 1]]), limbs=(8, 1), angle=(44, 34), env=FORK, first=0.12, reach=0.6,
                    lift=-0.03, boughs=3, twig=0.34, twigs=6, crook=0.8, node=0.022, full=0.86, grow=1.3, rich=1.2),
    "sal_aur": dict(lean=(6, 72), waist=0.28, bow=(-0.04, [[0, 0.5], [1, 1]]), limbs=(8, 1), angle=(48, 40), env=FORK, first=0.12, reach=0.6,
                    lift=-0.02, twig=0.2, twigs=8, crook=1.0, node=0.016, full=0.84, grow=1.27, rich=1.35),
    "sal_pen": dict(lean=(5, 36), waist=0.55, bow=(-0.02, [[0, 0.5], [1, 1]]), limbs=(12, 1), angle=(44, 32), env=FORK, first=0.16, reach=0.62,
                    lift=-0.04, boughs=4, twig=0.42, twigs=6, crook=0.6, node=0.03, full=0.82, grow=1.27),
    "sal_cap": dict(lean=(5, 46), waist=0.5, bow=(-0.03, [[0, 0.5], [1, 1]]), limbs=(11, 1), angle=(46, 34), env=FORK, first=0.16, reach=0.66,
                    lift=-0.04, boughs=4, twig=0.4, twigs=6, crook=0.9, node=0.03, full=0.82, grow=1.27),
    # The rods of the river's willows: tall, straight and steep, their side shoots short.
    "sal_acu": dict(lean=(4, 40), waist=0.55, bow=(0.006, [[0, 0], [1, 1.4]]), limbs=(12, 1), angle=(44, 30), env=VASE, first=0.2, reach=0.3,
                    lift=-0.02, twig=0.5, twigs=6, hang=0.08, crook=0.35, node=0.022, full=0.7, grow=1.25),
    "sal_tri": dict(lean=(4, 50), waist=0.48, bow=(0., [[0, 0], [1, 1]]), limbs=(11, 1), angle=(48, 34), env=VASE, first=0.16, reach=0.32,
                    lift=-0.04, twig=0.42, twigs=7, crook=0.5, node=0.024, full=0.78, grow=1.27),
    "sal_vim": dict(lean=(3, 36), waist=0.55, bow=(0.008, [[0, 0], [1, 1.6]]), limbs=(12, 1), angle=(34, 24), env=VASE, first=0.15, reach=0.28,
                    lift=-0.02, twig=0.55, twigs=5, hang=0.04, crook=0.25, node=0.026, full=0.72, grow=1.25),
    "sal_ros": dict(lean=(4, 66), waist=0.35, bow=(0.0, [[0, 0], [1, 1]]), limbs=(5, 1), angle=(38, 28), env=VASE, first=0.1, reach=0.4, bare=0.35, rich=1.5,
                    lift=-0.06, twig=0.12, twigs=4, crook=0.5, node=0.011, full=0.7, grow=1.25),
    # (The alder buckthorn: few slender stems, its limbs standing far out, thin - the light goes through it.)
    "fra_aln": dict(lean=(5, 42), waist=0.55, bow=(-0.01, [[0, 0.4], [1, 1]]), limbs=(12, 1), angle=(54, 44), env=FORK, first=0.16, reach=0.6,
                    lift=-0.03, twig=0.28, twigs=8, crook=0.6, node=0.03, full=0.68, grow=1.22),
    # The hazel: a sheaf of straight rods from one stool, bowing out at the top, the leaves in flat sprays.
    "cor_ave": dict(lean=(4, 52), waist=0.45, bow=(0.008, [[0, 0], [0.5, 0.6], [1, 1.6]]), limbs=(10, 1), angle=(48, 42), env=FORK, first=0.16,
                    reach=0.55, lift=0.0, twig=0.34, twigs=6, crook=0.5, node=0.045, full=0.84, grow=1.08, flat=0.75),
    "euo_eur": dict(lean=(4, 40), waist=0.5, bow=(-0.02, [[0, 0.5], [1, 1]]), limbs=(12, 2), angle=(42, 32), env=FORK, first=0.12, reach=0.6,
                    lift=-0.03, twig=0.28, twigs=8, crook=0.55, pair=True, node=0.034, full=0.76, grow=1.22),
    "euo_ver": dict(lean=(5, 44), waist=0.5, bow=(-0.02, [[0, 0.5], [1, 1]]), limbs=(11, 2), angle=(46, 36), env=FORK, first=0.12, reach=0.6,
                    lift=-0.03, twig=0.2, twigs=7, crook=0.6, pair=True, node=0.026, full=0.68, grow=1.22),
    "vib_opu": dict(lean=(5, 66), waist=0.32, bow=(0.01, [[0, 0], [1, 1.5]]), limbs=(9, 2), angle=(42, 34), env=FORK, first=0.1, reach=0.7,
                    lift=-0.03, twig=0.26, twigs=7, crook=0.5, pair=True, node=0.055, full=0.82, grow=1.08),
    "lon_xyl": dict(lean=(5, 68), waist=0.34, bow=(0.008, [[0, 0], [1, 1.4]]), limbs=(10, 2), angle=(48, 42), env=FORK, first=0.1, reach=0.6,
                    lift=0.0, twig=0.2, twigs=7, crook=0.6, pair=True, node=0.026, full=0.8, grow=1.22),
    "pad_avi": dict(lean=(4, 44), waist=0.48, bow=(0.002, [[0, 0], [1, 1]]), limbs=(15, 1), angle=(48, 38), env=FORK, first=0.12, reach=0.64,
                    lift=0.02, boughs=5, twig=0.36, twigs=6, hang=0.06, crook=0.6, node=0.036, full=0.82, grow=1.22),
    "ame_spi": dict(lean=(3, 34), waist=0.5, bow=(-0.01, [[0, 0.5], [1, 1]]), limbs=(10, 1), angle=(44, 32), env=VASE, first=0.2, reach=0.26,
                    lift=-0.04, twig=0.22, twigs=6, crook=0.4, node=0.026, full=0.74, grow=1.22),
    # The raspberry: a thicket of upright canes, hardly branched, leafy all along, their tips nodding.
    "rub_ida": dict(lean=(2, 18), bow=(0.02, [[0, 0], [0.5, 0.2], [1, 2.4]]), rim=0.95, limbs=(9, 1), angle=(52, 44), env=[[0, 0.7], [0.5, 1], [1, 0.6]],
                    first=0.18, reach=0.13, lift=-0.02, crook=0.35, node=0.05, bare=0.12, full=0.8, grow=1.06),
    # The dewberry: canes that arch over the ground and lie on it.
    "rub_cae": dict(lean=(6, 66), bow=(0.014, [[0, 0.4], [1, 1.6]]), rim=1.1, limbs=(11, 1), angle=(60, 50), env=[[0, 0.9], [0.5, 1], [1, 0.5]],
                    first=0.1, reach=0.24, lift=-0.12, crook=0.6, node=0.05, bare=0.08, full=0.7, grow=1.08),
    # The dog rose: long canes that climb and bow over into a mound, side shoots standing up along their backs.
    "ros_can": dict(lean=(8, 62), waist=0.36, bow=(0.04, [[0, 0], [0.35, 0.6], [1, 1.6]]), limbs=(9, 1), angle=(42, 36),
                    env=FORK, first=0.1, reach=0.62, lift=-0.02, twig=0.18, twigs=7, crook=0.45, node=0.034,
                    bare=0.3, full=0.76, grow=1.14, thorns=("Stems", 9, 0.007)),
    "ros_maj": dict(lean=(4, 48), waist=0.32, bow=(0.006, [[0, 0], [1, 1.2]]), limbs=(8, 1), angle=(44, 36), env=FORK, first=0.1, reach=0.5,
                    lift=-0.04, crook=0.5, node=0.026, bare=0.3, full=0.72, grow=1.11),
    # The hawthorn: a small tree of a few grey stems, zigzag, its crown a thicket of short spurs and thorns.
    "cra_mon": dict(lean=(6, 58), waist=0.42, bow=(-0.03, [[0, 0.6], [1, 1]]), limbs=(12, 1), angle=(50, 38), env=FORK, first=0.12, reach=0.72,
                    lift=-0.01, boughs=7, twig=0.3, twigs=7, crook=1.35, node=0.026, full=0.86, grow=1.27, thorns=("Boughs", 5, 0.016), rich=1.2),
    "sam_nig": dict(lean=(5, 66), waist=0.34, bow=(0.008, [[0, 0], [1, 1.3]]), limbs=(10, 2), angle=(42, 36), env=FORK, first=0.1, reach=0.72,
                    lift=-0.03, boughs=4, twig=0.34, twigs=4, crook=0.8, pair=True, node=0.08, full=0.84, grow=1.03),
    "sam_rac": dict(lean=(5, 56), waist=0.4, bow=(0.008, [[0, 0], [1, 1.3]]), limbs=(10, 2), angle=(44, 38), env=FORK, first=0.12, reach=0.66,
                    lift=0.0, twig=0.3, twigs=5, crook=0.7, pair=True, node=0.075, full=0.8, grow=1.03),
    "syr_vul": dict(lean=(3, 42), waist=0.46, bow=(-0.03, [[0, 0.5], [1, 1]]), limbs=(10, 2), angle=(36, 28), env=FORK, first=0.18, reach=0.55,
                    lift=-0.06, twig=0.28, twigs=6, crook=0.8, pair=True, node=0.05, full=0.86, grow=1.17),
    "phi_cor": dict(lean=(3, 48), waist=0.4, bow=(0.012, [[0, 0], [1, 1.5]]), limbs=(12, 2), angle=(42, 36), env=FORK, first=0.12, reach=0.55,
                    lift=0.0, twig=0.26, twigs=6, crook=0.45, pair=True, node=0.044, full=0.84, grow=1.17),
    "rib_nig": dict(lean=(5, 62), waist=0.36, bow=(-0.03, [[0, 0.4], [1, 1]]), limbs=(7, 1), angle=(40, 34), env=FORK, first=0.14, reach=0.6,
                    lift=-0.04, twig=0.18, twigs=4, crook=0.6, node=0.036, full=0.82, grow=1.06),
    "rib_uva": dict(lean=(8, 70), waist=0.3, bow=(0.014, [[0, 0], [1, 1.4]]), limbs=(8, 1), angle=(46, 40), env=FORK, first=0.1, reach=0.6,
                    lift=0.0, twig=0.12, twigs=5, crook=0.8, node=0.018, full=0.78, grow=1.14, thorns=("Stems", 12, 0.008)),
    "amo_fru": dict(lean=(4, 42), waist=0.58, bow=(-0.02, [[0, 0.5], [1, 1]]), limbs=(9, 1), angle=(46, 34), env=[[0, 0.7], [0.5, 1], [1, 0.5]],
                    first=0.3, reach=0.3, lift=-0.05, twig=0.24, twigs=4, crook=0.55, node=0.045, full=0.72, grow=1.08),
    "pru_cer": dict(lean=(5, 52), waist=0.46, bow=(0.002, [[0, 0], [1, 1]]), limbs=(14, 1), angle=(48, 38), env=FORK, first=0.16, reach=0.66,
                    lift=0.0, boughs=6, twig=0.3, twigs=6, hang=0.03, crook=0.85, node=0.026, full=0.82, grow=1.25),
    # The brooms: a sheaf of green switches, their leaves small and few.
    "cyt_sco": dict(lean=(3, 42), waist=0.55, bow=(0.004, [[0, 0], [1, 1.3]]), limbs=(13, 1), angle=(26, 18), env=VASE, first=0.15, reach=0.42,
                    lift=-0.03, twig=0.28, twigs=8, crook=0.35, node=0.02, full=0.6, grow=1.25),
    "cha_rut": dict(lean=(4, 48), waist=0.5, bow=(0.008, [[0, 0], [1, 1.3]]), limbs=(10, 1), angle=(34, 26), env=VASE, first=0.15, reach=0.38,
                    lift=-0.02, twig=0.2, twigs=6, crook=0.4, node=0.016, full=0.72, grow=1.22, rich=1.3),
    "hip_rha": dict(lean=(6, 62), waist=0.36, bow=(-0.02, [[0, 0.5], [1, 1]]), limbs=(11, 1), angle=(54, 44), env=FORK, first=0.14, reach=0.6,
                    lift=-0.01, twig=0.2, twigs=8, crook=1.2, node=0.013, full=0.78, grow=1.6, thorns=("Limbs", 5, 0.018), rich=1.7),
    # The juniper: a column of steep stems clothed from the ground in short shoots full of needles.
    "jun_com": dict(lean=(1, 16), waist=0.3, tip=1.5, rich=1.5, bow=(-0.02, [[0, 0.6], [1, 1]]), young=0.8, limbs=(34, 1), angle=(62, 30), env=[[0, 1], [0.5, 0.85], [1, 0.3]],
                    first=0.02, reach=0.36, lift=-0.04, twig=0.16, twigs=6, crook=0.4, node=0.026, full=0.93, grow=1.33),
    # The young pine and spruce that seed themselves into the Zone's fields and clearings: one leader, a whorl of limbs a year,
    # the lowest still on the ground; in the bark and the needles of the grown tree (skin).
    "y_pin_syl": dict(skin="pin_syl", leader=True, lean=(0, 4), waist=0.2, bow=(0.0, [[0, 0], [1, 1]]), young=0, limbs=(45, 5), angle=(80, 48),
                      env=[[0, 1], [0.25, 1], [0.6, 0.6], [1, 0.14]], first=0.05, reach=0.44, lift=-0.05, twig=0.24, twigs=8, crook=0.5, node=0.05,
                      bare=0.72, full=0.74, grow=1.3),
    "y_pic_abi": dict(skin="pic_abi", leader=True, lean=(0, 3), waist=0.2, bow=(0.0, [[0, 0], [1, 1]]), young=0, limbs=(70, 5), angle=(92, 52),
                      env=[[0, 1], [0.5, 0.55], [1, 0.07]], first=0.03, reach=0.28, lift=-0.04, twig=0.2, twigs=10, crook=0.3, node=0.04,
                      bare=0.5, full=0.86, grow=1.3),
}
# model: species, height, width, the foliage's foot, a stem's diameter at its foot (m), the stems, the stool's radius (m), seed.
SIZES = {
    "sal_cin_s1": ("sal_cin", 4.4, 5.6, 0.15, 0.075, 24, 0.75, 1), "sal_cin_s2": ("sal_cin", 3.0, 4.0, 0.12, 0.045, 22, 0.55, 2),
    "sal_cin_s3": ("sal_cin", 2.0, 2.6, 0.1, 0.028, 16, 0.35, 3),
    "sal_aur_s1": ("sal_aur", 2.2, 2.8, 0.1, 0.024, 22, 0.4, 11), "sal_aur_s2": ("sal_aur", 1.3, 1.6, 0.07, 0.014, 16, 0.25, 12),
    "sal_pen_s1": ("sal_pen", 5.6, 4.2, 0.5, 0.12, 6, 0.3, 21), "sal_pen_s2": ("sal_pen", 3.2, 2.5, 0.3, 0.06, 5, 0.2, 22),
    "sal_cap_s1": ("sal_cap", 5.6, 5.0, 0.6, 0.12, 5, 0.28, 31), "sal_cap_s2": ("sal_cap", 3.2, 2.9, 0.3, 0.06, 5, 0.2, 32),
    "sal_acu_s1": ("sal_acu", 5.0, 4.2, 0.4, 0.048, 24, 0.45, 41), "sal_acu_s2": ("sal_acu", 3.0, 2.6, 0.2, 0.026, 22, 0.35, 42),
    "sal_tri_s1": ("sal_tri", 4.6, 4.4, 0.3, 0.05, 20, 0.45, 51), "sal_tri_s2": ("sal_tri", 2.8, 2.7, 0.2, 0.028, 18, 0.35, 52),
    "sal_vim_s1": ("sal_vim", 5.0, 3.8, 0.35, 0.04, 27, 0.4, 61), "sal_vim_s2": ("sal_vim", 3.2, 2.5, 0.2, 0.025, 24, 0.32, 62),
    "sal_ros_s1": ("sal_ros", 0.9, 1.2, 0.06, 0.009, 24, 0.22, 71), "sal_ros_s2": ("sal_ros", 0.55, 0.75, 0.04, 0.006, 19, 0.15, 72),
    "fra_aln_s1": ("fra_aln", 3.6, 3.2, 0.5, 0.045, 7, 0.28, 81), "fra_aln_s2": ("fra_aln", 2.3, 1.9, 0.3, 0.026, 9, 0.22, 82),
    "fra_aln_s3": ("fra_aln", 3.0, 2.2, 0.45, 0.038, 8, 0.22, 83),
    "cor_ave_s1": ("cor_ave", 5.2, 5.2, 0.35, 0.07, 19, 0.45, 91), "cor_ave_s2": ("cor_ave", 3.6, 3.7, 0.25, 0.042, 16, 0.38, 92),
    "cor_ave_s3": ("cor_ave", 2.3, 2.2, 0.15, 0.022, 14, 0.28, 93),
    "euo_eur_s1": ("euo_eur", 3.6, 2.9, 0.25, 0.05, 8, 0.28, 101), "euo_eur_s2": ("euo_eur", 2.2, 1.8, 0.15, 0.025, 8, 0.22, 102),
    "euo_ver_s1": ("euo_ver", 2.2, 1.9, 0.25, 0.022, 7, 0.22, 111), "euo_ver_s2": ("euo_ver", 1.4, 1.2, 0.15, 0.013, 10, 0.18, 112),
    "vib_opu_s1": ("vib_opu", 3.5, 3.4, 0.15, 0.04, 14, 0.4, 121), "vib_opu_s2": ("vib_opu", 2.2, 2.1, 0.1, 0.023, 18, 0.3, 125),
    "lon_xyl_s1": ("lon_xyl", 2.2, 2.4, 0.12, 0.022, 20, 0.32, 131), "lon_xyl_s2": ("lon_xyl", 1.4, 1.5, 0.08, 0.013, 17, 0.24, 132),
    "pad_avi_s1": ("pad_avi", 5.4, 4.6, 0.4, 0.1, 10, 0.3, 141), "pad_avi_s2": ("pad_avi", 3.2, 2.7, 0.25, 0.05, 12, 0.24, 142),
    "ame_spi_s1": ("ame_spi", 3.8, 2.6, 0.5, 0.032, 24, 0.45, 151), "ame_spi_s2": ("ame_spi", 2.4, 1.7, 0.3, 0.019, 20, 0.35, 152),
    "rub_ida_s1": ("rub_ida", 1.6, 2.2, 0.15, 0.011, 32, 0.8, 161), "rub_ida_s2": ("rub_ida", 1.1, 1.5, 0.1, 0.008, 24, 0.55, 162),
    "rub_cae_s1": ("rub_cae", 0.8, 2.2, 0.0, 0.006, 30, 0.4, 171), "rub_cae_s2": ("rub_cae", 0.5, 1.4, 0.0, 0.005, 22, 0.3, 172),
    "ros_can_s1": ("ros_can", 2.6, 4.0, 0.1, 0.022, 22, 0.4, 181), "ros_can_s2": ("ros_can", 1.8, 2.9, 0.08, 0.015, 18, 0.3, 182),
    "ros_maj_s1": ("ros_maj", 1.4, 1.7, 0.2, 0.009, 32, 0.45, 191), "ros_maj_s2": ("ros_maj", 0.95, 1.2, 0.12, 0.007, 24, 0.32, 192),
    "cra_mon_s1": ("cra_mon", 4.1, 3.9, 0.3, 0.095, 9, 0.22, 201), "cra_mon_s2": ("cra_mon", 2.8, 2.7, 0.2, 0.05, 7, 0.2, 202),
    "cra_mon_s3": ("cra_mon", 3.4, 3.0, 0.5, 0.095, 4, 0.12, 203),
    "sam_nig_s1": ("sam_nig", 4.6, 5.0, 0.25, 0.085, 12, 0.45, 211), "sam_nig_s2": ("sam_nig", 2.8, 3.1, 0.15, 0.042, 11, 0.35, 212),
    "sam_rac_s1": ("sam_rac", 3.0, 3.0, 0.25, 0.042, 11, 0.28, 221), "sam_rac_s2": ("sam_rac", 1.8, 1.8, 0.15, 0.022, 13, 0.22, 222),
    "syr_vul_s1": ("syr_vul", 4.6, 4.0, 0.35, 0.07, 19, 0.45, 231), "syr_vul_s2": ("syr_vul", 2.8, 2.3, 0.2, 0.035, 19, 0.35, 232),
    "phi_cor_s1": ("phi_cor", 3.0, 2.9, 0.15, 0.03, 20, 0.35, 241), "phi_cor_s2": ("phi_cor", 2.0, 1.9, 0.1, 0.018, 17, 0.28, 242),
    "rib_nig_s1": ("rib_nig", 1.6, 1.8, 0.12, 0.018, 16, 0.3, 251), "rib_nig_s2": ("rib_nig", 1.1, 1.2, 0.08, 0.012, 14, 0.22, 252),
    "rib_uva_s1": ("rib_uva", 1.1, 1.5, 0.1, 0.013, 20, 0.24, 261), "rib_uva_s2": ("rib_uva", 0.75, 1.0, 0.07, 0.009, 19, 0.18, 263),
    "amo_fru_s1": ("amo_fru", 2.7, 2.5, 0.6, 0.034, 15, 0.35, 271), "amo_fru_s2": ("amo_fru", 1.6, 1.5, 0.35, 0.02, 12, 0.28, 272),
    "pru_cer_s1": ("pru_cer", 4.6, 4.6, 0.45, 0.09, 8, 0.28, 281), "pru_cer_s2": ("pru_cer", 2.8, 2.8, 0.25, 0.045, 8, 0.22, 282),
    "cyt_sco_s1": ("cyt_sco", 1.8, 1.8, 0.12, 0.022, 19, 0.25, 291), "cyt_sco_s2": ("cyt_sco", 1.2, 1.2, 0.08, 0.014, 15, 0.18, 292),
    "cha_rut_s1": ("cha_rut", 1.5, 1.5, 0.15, 0.014, 19, 0.25, 301), "cha_rut_s2": ("cha_rut", 0.9, 0.9, 0.1, 0.009, 14, 0.18, 302),
    "hip_rha_s1": ("hip_rha", 2.9, 3.1, 0.18, 0.05, 12, 0.4, 311), "hip_rha_s2": ("hip_rha", 2.1, 2.5, 0.12, 0.03, 11, 0.32, 312),
    "jun_com_s1": ("jun_com", 3.0, 1.25, 0.1, 0.055, 7, 0.08, 321), "jun_com_s2": ("jun_com", 1.8, 0.9, 0.08, 0.035, 7, 0.07, 322),
    "jun_com_s3": ("jun_com", 1.2, 1.5, 0.06, 0.028, 21, 0.26, 323, dict(lean=(4, 80), waist=0.15, tip=2.3, limbs=(20, 1), reach=0.26, full=0.86, rich=1.9)),
    "y_pin_syl_s1": ("y_pin_syl", 4.6, 2.7, 0.25, 0.085, 1, 0.01, 331), "y_pin_syl_s2": ("y_pin_syl", 2.6, 1.7, 0.1, 0.046, 1, 0.01, 332),
    "y_pin_syl_s3": ("y_pin_syl", 1.3, 1.0, 0.06, 0.022, 1, 0.01, 333, dict(limbs=(25, 5))),
    "y_pic_abi_s1": ("y_pic_abi", 4.6, 2.4, 0.1, 0.08, 1, 0.01, 341), "y_pic_abi_s2": ("y_pic_abi", 2.4, 1.5, 0.06, 0.042, 1, 0.01, 342,
                                                                                         dict(limbs=(50, 5))),
}
# The most leaves of a bush and the triangles of its finest wood, by its height (m).
MOST_LEAVES = ((0.7, 5000), (1.0, 8000), (1.5, 12000), (2.0, 17000), (2.6, 23000), (3.4, 30000), (4.2, 36000), (9, 42000))
WOOD = ((0.7, 4000), (1.0, 6000), (1.5, 8500), (2.0, 11000), (2.6, 13500), (3.4, 16000), (4.2, 19000), (9, 22000))
# A quarter of a turn from pair to pair, as GOLDEN counts it.
QUARTER = 2.5


def by_height(table, height):
    return next(n for top, n in table if height <= top)


def habit(model):
    return dict(SPECIES[SIZES[model][0]], **(SIZES[model][8] if len(SIZES[model]) > 8 else {}))


def foliage(model, more=1.0):
    """How many leaves the bush wears and how long one is (m), as a tree's are worked out (`habits.foliage`)."""
    species, height, width, foot = SIZES[model][:4]
    h = habit(model)
    long_leaf, wide_leaf, cover = leaf_of(h.get("skin", species))
    side = 0.74 * width * (height - foot)
    one = wide_leaf / long_leaf * max(cover, 0.15)
    need = 2 * CLUMPED * side * -math.log(1 - h["full"]) / one
    most = by_height(MOST_LEAVES, height) * h.get("rich", 1)
    size = min(max(1.0, math.sqrt(need / most) / long_leaf), h["grow"]) * long_leaf
    return int(min(need / (size * size), most)), min(size * more, h["grow"] * long_leaf)


def shoots(source, parent, parent_len, count, node, first, last, length, along, angle, angle_along, crook, radius, turn, sides, segments,
           gravity, bend, spread, absolute=None, weld=False):
    """A generator of `count` branches a parent of `parent_len` metres, `node` of them at a node: their length a share of it, or
    `absolute` metres."""
    stretch = parent_len / FOOT * (last - first)
    out = {
        "from": source, "parent": parent,
        "Generation:Interval:Frequency": round(10 * max(count / node, 0.5) / max(stretch, 0.05), 3),
        "Generation:Interval:Count": node, "Generation:First": round(first, 3), "Generation:Last": last,
        "Generation:Interval:Spread": spread, "Generation:Interval:Spiral": turn,
        "Spine:Orientation:Start angle": {"value": round(angle / 180, 4), "variance": round(0.16 * angle / 180, 4), "parent": angle_along},
        "Spine:Noise:Early:Amount": round(0.3 * crook, 3),
        "Spine:Noise:Late:Amount": {"value": round(0.7 * crook, 3), "variance": round(0.25 * crook, 3)},
        "Spine:Noise:Late:Turbulence": 0.7,
        "Spine:Shape:Zigzag:Intensity": round(0.16 * crook, 3),
        "Spine:Shape:Gravity": {"value": gravity, "variance": round(0.2 * abs(gravity) + 0.01, 4), "profile": bend},
        "Skin:Radius:+ % of parent": {"value": radius, "variance": round(0.12 * radius, 3)},
        "Segments:Radial:Absolute": sides, "Segments:Radial: + Relative": 0,
        "Segments:Length:Absolute": segments, "Segments:Length: + Relative": 0, "Segments:Length:Optimization": 0.3,
        "Skin:Welding:Enabled": weld, "Physics:Bones": 1, "Materials:Branch:0:Material": "Bark",
    }
    if absolute:
        out["Spine:Length:Absolute"] = {"value": round(absolute / FOOT, 3), "variance": round(0.3 * absolute / FOOT, 3)}
        out["Spine:Length:+ % of parent"] = {"value": round(length, 4), "variance": round(0.3 * length, 4), "parent": along}
    else:
        out["Spine:Length:Absolute"] = 0
        out["Spine:Length:+ % of parent"] = {"value": round(length, 4), "variance": round(0.18 * length, 4), "parent": along}
    return out


def outline(lean, away, height, half, waist, tip):
    """The length of a stem that leans `lean` degrees and stands `away` from the stool's middle, up to the crown's outline: widest
    (`half`) at `waist` of its height, round above and below, flatter on top than an ellipse."""
    out, up, middle = math.sin(math.radians(lean)), math.cos(math.radians(lean)), waist * height
    low, high = 0.0, 2 * (height + half)
    for _ in range(40):
        at = (low + high) / 2
        y = at * up - middle
        inside = ((away + at * out) / half) ** tip + (abs(y) / (height - middle if y > 0 else middle + 0.25 * height)) ** tip < 1
        low, high = (at, high) if inside else (low, at)
    return max(low, 0.15 * height)


def lean_at(h, share):
    """The lean (degrees) of a stem that stands `share` of the stool's radius from its middle: the upright ones are more than the
    stool's middle holds, for the crown's top is farther from the stool than its sides are."""
    return h["lean"][0] + (h["lean"][1] - h["lean"][0]) * np.power(share, 1.5 if "waist" in h else 1.0)


def reach_of(model):
    """The length of a limb over its stem's: the stems share the crown between them - the directions within the rim's lean -, and
    a limb goes past the middle of the way to the next stem, or the bush is so many plumes with the sky between them."""
    h, stems = habit(model), SIZES[model][5]
    if "waist" not in h or h["env"] is FORK or h.get("leader"):
        return h["reach"]
    apart = math.sqrt(2 * math.pi * (1 - math.cos(math.radians(h["lean"][1]))) / stems)
    return min(max(h["reach"], 0.7 * apart / math.sin(math.radians(h["angle"][0]))), 0.6)


def foliage_of(parent, size, node, first, h):
    out = leaves(parent, size, node, first)
    out["Local Orientation:Sky influence"] = {"value": h.get("flat", 0.4), "variance": 0.25}
    if h.get("pair"):
        out["from"] = "___Leaves/__Opposite"
        out["Generation:Phyllotaxy:Nodes:Spiral"] = QUARTER
        out["Generation:Phyllotaxy:Nodes:Internode length"] = round(2 * out["Generation:Phyllotaxy:Nodes:Internode length"], 4)
    return out


def thorns(parent, a_metre, length):
    """Thorns and prickles: bare points of one segment, no bones of their own."""
    return {
        "from": "___Branches/__Little", "parent": parent, "Generation:Interval:Frequency": round(10 * a_metre * FOOT, 3),
        "Generation:Interval:Count": 1, "Generation:First": 0.04, "Generation:Last": 0.96, "Generation:Interval:Spread": 0.8,
        "Generation:Interval:Spiral": GOLDEN, "Spine:Length:Absolute": {"value": round(length / FOOT, 4), "variance": round(0.3 * length / FOOT, 4)},
        "Spine:Length:+ % of parent": 0, "Spine:Orientation:Start angle": {"value": 0.42, "variance": 0.08},
        "Spine:Noise:Late:Amount": 0, "Skin:Radius:Absolute": round(0.09 * length / FOOT, 5), "Skin:Radius:+ % of parent": 0,
        "Segments:Radial:Absolute": 3, "Segments:Radial: + Relative": 0, "Segments:Length:Absolute": 1, "Segments:Length: + Relative": 0,
        "Segments:Length:Optimization": 1, "Skin:Welding:Enabled": False, "Physics:Bones": 0, "Materials:Branch:0:Material": "Bark",
    }


def stem_ends(model, k):
    """The stems' lengths (m) by how far from the stool's middle they stand, up to the crown's outline."""
    height, width, stool, h = SIZES[model][1], SIZES[model][2], SIZES[model][6], habit(model)
    if "waist" in h:
        return [[r, outline(lean_at(h, r), stool * r, height * k["stem"], width / 2 * k["wide"], h["waist"], h.get("tip", 2.3))]
                for r in (0, 0.2, 0.4, 0.6, 0.8, 1)]
    return [[r, height * k["stem"] * (0.92 + (0.08 if r else 0)) * (1 + (h["rim"] * k["wide"] - 1) * max(r - 0.4, 0) / 0.6)] for r in (0, 0.4, 0.7, 1)]


def recipe(model, k):
    """A model's recipe by its habit and the fit's corrections `k` (stem: the outline's height, wide: its width, over the bush's;
    foot: where they start; twig: the twigs' number; leaf: the leaves' spacing; size: a leaf's length; stand: which of the even
    stools)."""
    species, height, width, foot, base, stems, stool, seed = SIZES[model][:8]
    h = habit(model)
    stood, young_stood = even_stools(model, k)
    crook, (limbs, node) = h["crook"], h["limbs"]
    skin = h.get("skin", species)
    reach = reach_of(model) * (k["wide"] / 0.88 if h.get("leader") else 1)
    # (A longer limb bears more.)
    longer = (reach / h["reach"]) ** 0.7
    _, size = foliage(model, k["size"])
    more = k["twig"] ** 0.5
    lean = h["lean"]
    ends = stem_ends(model, k)
    stem = max(length for _, length in ends)
    ends = [[r, round(length / stem, 3)] for r, length in ends]
    few = min(1.0, (height / SIZES[model.rsplit("_", 1)[0] + "_s1"][1]) ** 0.35)
    turn = QUARTER if node == 2 else GOLDEN
    start = min(max(h["first"] * k["foot"], 0.02), 0.5)
    thin = [[0, 1], [0.25, 0.82], [0.6, 0.55], [1, 0.16]]
    generators = {
        "Tree": {"Random Seeds:Generation": seed, "Shape:Radius": round(stool / FOOT, 3)},
        "Stems": {
            "from": "____Trunks/Several", "parent": "Tree", "Random Seeds:Generation": stood, "Generation:Absolute:Number": stems,
            "Spine:Length:Absolute": {"value": round(stem / FOOT, 3), "variance": round(0.07 * stem / FOOT, 3),
                                      "parent": ends},
            # (A stem's angle is counted from the ground.)
            "Spine:Orientation:Start angle": {"value": round((90 - lean[0]) / 180, 4), "variance": round((2 + 0.08 * lean[1]) / 180, 4),
                                              "parent": [[r, round((90 - lean_at(h, r)) / (90 - lean[0]), 3)] for r in (0, 0.2, 0.4, 0.6, 0.8, 1)]},
            "Spine:Shape:Gravity": {"value": h["bow"][0], "variance": round(0.2 * abs(h["bow"][0]) + 0.01, 4), "profile": h["bow"][1]},
            "Spine:Noise:Early:Amount": round(0.25 * crook, 3),
            "Spine:Noise:Late:Amount": {"value": round(0.6 * crook, 3), "variance": round(0.2 * crook, 3), "profile": [[0, 0.3], [1, 1]]},
            "Spine:Shape:Zigzag:Intensity": round(0.08 * crook, 3),
            "Skin:Radius:Absolute": {"value": round(0.5 * base / FOOT, 4), "variance": round(0.12 * base / FOOT, 4), "profile": thin},
            "Displacement:Amount": 0, "Displacement:Flares:Radius": 1.25, "Displacement:Flares:Height": 0.05,
            "UV Mapping:U:Absolute": 1, "Segments:Radial:Absolute": 7 if base > 0.07 else 6 if base > 0.035 else 5 if base > 0.015 else 4,
            "Segments:Radial: + Relative": 0, "Segments:Length:Absolute": 9 if height > 1 else 6, "Segments:Length: + Relative": 0,
            "Segments:Length:Optimization": 0, "Physics:Bones": 1, "Materials:Branch:0:Material": "Bark",
        },
    }
    generators["Limbs"] = shoots(
        "___Branches/__Big", "Stems", stem, limbs * few * (more if not h.get("twigs") else 1), node, start, 0.98, reach, h["env"],
        h["angle"][0], [[0, 1], [1, round(h["angle"][1] / h["angle"][0], 3)]], crook, 0.55, turn, 3 if base < 0.05 else 4, 4, h["lift"],
        [[0, 0.4], [1, 1]], 0.4)
    limb = stem * reach * 0.75
    bearers = [("Stems", stem, h.get("bare", 0.82)), ("Limbs", limb, 0.1 if not h.get("twigs") else 0.55)]
    hang = h.get("hang", 0.0)
    carrier, length = "Limbs", limb
    if h.get("boughs"):
        generators["Boughs"] = shoots(
            "___Branches/__Little", "Limbs", limb, h["boughs"] * longer * more, 1, 0.22, 1, 0.5, [[0, 1], [1, 0.6]], 50, [[0, 1.1], [1, 0.75]], crook, 0.6,
            GOLDEN, 3, 3, 0.5 * hang + 0.5 * h["lift"], [[0, 0.4], [1, 1]], 0.6)
        carrier, length = "Boughs", limb * 0.5 * 0.8
        bearers.append(("Boughs", length, 0.5))
    if h.get("twigs"):
        small = h["twig"] * (0.55 + 0.45 * few)
        for name, parent, parent_len, number, first in (
                ("Twigs", carrier, length, h["twigs"] * (1 if h.get("boughs") else longer) * more, 0.15), ("Stem twigs", "Stems", stem, 1.4 * limbs * few * more, min(1.4 * start, 0.5))) + (
                (("Limb twigs", "Limbs", limb, 0.8 * h["twigs"] * more, 0.4),) if h.get("boughs") else ()):
            generators[name] = shoots(
                "___Branches/__Little", parent, parent_len, number, node, first, 1, 0.06, [[0, 1], [1, 1]], h["angle"][0] * 0.95, [[0, 1.1], [1, 0.7]],
                crook, 0.55, turn, 3, 2, hang + 0.5 * h["lift"], [[0, 0.4], [1, 1]], 0.7, absolute=small)
            bearers.append((name, small, 0.05))
    young = round(stems * h.get("young", 0.7 if foot < 0.1 * height else 0.0))
    if young:
        generators["Young shoots"] = dict(generators["Stems"], **{
            "Random Seeds:Generation": young_stood, "Generation:Absolute:Number": young,
            "Spine:Length:Absolute": {"value": round(0.34 * height / FOOT, 3), "variance": round(0.13 * height / FOOT, 3)},
            "Spine:Orientation:Start angle": {"value": round((90 - 0.8 * lean[1]) / 180, 4), "variance": round(0.35 * lean[1] / 180, 4),
                                              "parent": [[0, 1.15], [1, 0.9]]},
            "Skin:Radius:Absolute": {"value": round(0.2 * base / FOOT, 4), "variance": round(0.05 * base / FOOT, 4), "profile": thin},
            "Segments:Radial:Absolute": 3, "Segments:Length:Absolute": 4, "Displacement:Flares:Radius": 1.0})
        bearers.append(("Young shoots", 0.34 * height, 0.04))
        if h.get("twigs"):
            generators["Young twigs"] = shoots(
                "___Branches/__Little", "Young shoots", 0.34 * height, 6, node, 0.15, 1, 0.12, [[0, 1], [1, 0.6]], h["angle"][0], [[0, 1.1], [1, 0.7]],
                crook, 0.55, turn, 3, 2, 0.5 * hang, [[0, 0.4], [1, 1]], 0.7, absolute=0.7 * h["twig"] * few)
            bearers.append(("Young twigs", 0.7 * h["twig"] * few, 0.05))
    for name, _, first in bearers:
        generators["Leaves of " + name.lower()] = foliage_of(name, size, h["node"] * k["leaf"] * (1.5 if name in ("Stems", "Limbs") else 1), first, h)
    if h.get("thorns"):
        parent, a_metre, long_thorn = h["thorns"]
        generators["Thorns"] = thorns(parent, a_metre, long_thorn)
    return {
        "season": 0.25,
        "meshes": {"Leaf flat": {"Filename": f"leaf_{skin}.obj"}},
        "materials": {
            "Bark": {"from": OAK + "::Oak_bark", "SeasonCurve": [[0, 1], [1, 1]],
                     "Color": {"TexFilename": f"../tex/{skin}_bark.png"}, "Normal": {"TexFilename": f"../tex/{skin}_bark_normal.png"}},
            "Leaf": {"from": OAK + "::Front_01_Summer", "SeasonCurve": [[0, 1], [1, 1]], "CutoutMeshID": "Leaf flat", "Atlas": 2,
                     "VariationAmount": 0, "Color": {"TexFilename": f"../tex/{skin}_leaf.png"},
                     "Opacity": {"TexFilename": f"../tex/{skin}_leaf_opacity.png"}}},
        "generators": generators,
    }


def lopsided(shares, ends, stool, height, width):
    """How far a stool whose stems stand `shares` of its radius from the middle, at even angles round it, is from an even one:
    their weight off the middle, low down and up in the crown, the widest gap between the stems that reach its side, and too few
    of them in its middle or at its rim. `ends`: a stem's lean (radians) and length by its share."""
    n = len(shares)
    turn = 2 * np.pi * (np.arange(n) + 0.5) / n
    lean, length = ends(shares)
    way = np.stack([np.cos(turn), np.sin(turn)], axis=1)
    out, up = length * np.sin(lean), length * np.cos(lean)
    off = 0.0
    for at in (0.5, 0.75, 1.0):
        spot = way * (stool * shares + at * out)[:, None]
        for weight in (np.clip(at * up / height, 0.05, 1), np.clip(1 - at * up / height, 0.05, 1)):
            off += np.hypot(*(spot * weight[:, None]).sum(axis=0) / weight.sum()) / (0.5 * width)
    far = np.sort(turn[out > 0.55 * out.max()])
    gap = np.diff(np.append(far, far[0] + 2 * np.pi)).max() / (2 * np.pi)
    uneven = np.abs(np.sort(shares) ** 2 - (np.arange(n) + 0.5) / n).max()
    return off + 2.5 * max(gap - 1.5 / n, 0) + 1.5 * uneven


def even_stools(model, k):
    """The seeds of the two most even stools of a bush: its stems' and its young shoots'."""
    _, height, width, _, _, stems, stool, seed = SIZES[model][:8]
    curve, h = stem_ends(model, k), habit(model)

    def ends(shares):
        return np.radians(lean_at(h, shares)), np.interp(shares, *np.transpose(curve))

    stools = json.loads((HERE / "stools.json").read_text(encoding="utf-8"))
    off = {s: lopsided(np.array(row[:stems]) / 1000, ends, stool, height, width) for s, row in stools.items()}
    # (One of the few best by the model's own number: two sizes of a species stand differently.)
    best, at = sorted(off, key=off.get), (seed + k["stand"]) % 3 + 6 * (k["stand"] // 3)
    return int(best[at]), int(best[at + 3])


def fit(model, work, out, steps=8):
    """The model's recipe corrected until the bush has its measures; the best build is kept when it is near them."""
    species, height, width, foot = SIZES[model][:4]
    h, (count, _) = habit(model), foliage(model)
    long_leaf, _, opaque = leaf_of(h.get("skin", species))
    rich = h.get("rich", 1)
    wood, longest, most = by_height(WOOD, height) * rich, h["grow"] * long_leaf * 0.999, by_height(MOST_LEAVES, height) * rich
    k = dict(stem=0.9, wide=0.88, foot=1.0, twig=1.0, leaf=1.0, size=1.0, stand=0)
    outlined = None if h.get("leader") or "waist" not in h else (h["waist"], h.get("tip", 2.3), height, width)
    folder = work / model
    folder.mkdir(parents=True, exist_ok=True)
    best = None
    for step in range(steps):
        text = recipe(model, k)
        file = folder / f"{model}.json"
        file.write_text(json.dumps(text, indent=1), encoding="utf-8")
        st9 = build_st.build(file, folder, folder, quiet=True)
        m = st9_mesh.measure(st9, opaque, max(1.0, 5.0 / height), outlined)
        capped = foliage(model, k["size"])[1] >= longest
        off = (abs(m["height"] / height - 1) / 0.05, abs(m["width"] / width - 1) / 0.08, max(abs(m["foot"] - foot) - 0.02 * height, 0) / (0.04 * height),
               max(m["leaves"] / count - 1.06, (0.92 if m["hidden"] < h["full"] - 0.05 else 0.7) - m["leaves"] / count, 0) / 0.05,
               max(m["wood"] / wood - 1, 0) / 0.05, max(m["notch"] - 0.2, 0) / 0.06,
               0.0 if capped and m["hidden"] < h["full"] else max(abs(m["hidden"] - h["full"]) - 0.02, 0) / 0.04)
        if capped and m["hidden"] < h["full"] - 0.03:
            # (Real leaves and still a bush one sees through: it wears more of them.)
            count = min(most, count * min(1.7, math.log(1 - h["full"]) / math.log(1 - max(m["hidden"], 0.05))))
            off += (0.0 if count >= most * 0.99 else (h["full"] - m["hidden"]) / 0.06,)
        # (Still see-through with wood to spare: the same leaves on more twigs, farther from each other.)
        open_crown = m["hidden"] < h["full"] - 0.04 and m["wood"] < 0.88 * wood
        if open_crown:
            off += (min(2.4, (h["full"] - m["hidden"]) / 0.06),)
        score = max(off)
        if best is None or score < best[0]:
            best = (score, text, m, st9.read_bytes())
        if score <= 1.0:
            break
        k["stand"] += m["notch"] > 0.26 and step > 0
        k["stem"] *= (height / m["height"]) ** 0.9
        k["wide"] = min(2.0, max(0.3, k["wide"] * (width / m["width"]) ** 1.1))
        k["foot"] = min(3.0, max(0.05, k["foot"] + 0.7 * (foot - m["foot"]) / (h["first"] * height)))
        turn = min(2.2, max(0.4, 0.9 * wood / m["wood"])) if open_crown or m["wood"] > wood else 1.0
        k["twig"] = min(5.0, max(0.08, k["twig"] * turn))
        k["size"] *= min(1.3, max(0.75, math.sqrt(math.log(1 - h["full"]) / math.log(1 - min(max(m["hidden"], 0.05), 0.97)))))
        k["leaf"] *= min(2.5, max(0.4, m["leaves"] * turn ** 0.8 / (0.95 * count)))
    score, text, m, data = best
    said = (f"{m['height']:.2f}/{height} m, {m['width']:.2f}/{width} wide, leaves from {m['foot']:.2f}/{foot}, wood {m['wood']}/{wood:.0f}, "
            f"leaves {m['leaves']}/{count:.0f} of {100 * m['leaf']:.1f} cm, {m['hidden'] * 100:.0f}/{h['full'] * 100:.0f} % hidden, notch {m['notch']:.2f}, bones {m['bones']}, "
            f"{len(data) / 1048576:.1f} MB, off {score:.1f}, {step + 1} builds")
    if score > 2.5:
        raise ValueError(f"does not fit: {said}")
    (HERE / "recipes" / f"{model}.json").write_text(json.dumps(text, separators=(",", ":")) + "\n", encoding="utf-8")
    (out / f"{model}.st9").write_bytes(data)
    return f"{model}: {said}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("work", type=Path)
    parser.add_argument("--only", default="")
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--steps", type=int, default=8)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    only = [x for x in args.only.split(",") if x]
    out = args.out or args.work / "out"
    out.mkdir(parents=True, exist_ok=True)
    models = [m for m in SIZES if not only or m in only or SIZES[m][0] in only]
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        tasks = {pool.submit(fit, m, args.work, out, args.steps): m for m in models}
        for task in concurrent.futures.as_completed(tasks):
            try:
                print(task.result(), flush=True)
            except (Exception, SystemExit) as error:
                failed += 1
                print(f"{tasks[task]}: FAILED {error}", flush=True)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
