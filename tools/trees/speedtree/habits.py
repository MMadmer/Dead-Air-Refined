"""The species' habits and the recipes made from them (README.md, "A species from nothing").

    python -I habits.py <work dir> [--only <species or model>,...] [--jobs 4] [--out <dir>]

`SPECIES` says what a tree of a species is - how it branches, how its limbs stand and hang, how crooked it is, its leaf -
and `SIZES` the trees it is modelled as: the height, the crown's width, the height its crown starts at and the trunk's
diameter at breast height, all in metres and all a real tree's of the Kyiv Polesie (the species' photograph packs,
docs/dead-air/TREE_DATA.md). A model is fitted: its recipe is built, the model measured - height, crown, wood triangles,
leaves -, and the recipe corrected until the tree has its measures within a few per cent; the recipe that does is
written to `recipes/<model>.json`, which is the tree from then on (`build_st.py` builds it without this script).
`--out` takes the fitted models.
"""
import argparse
import concurrent.futures
import json
import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import build_st  # noqa: E402
import st9_mesh  # noqa: E402

FOOT = 0.3048
OAK = "C:/Program Files/SpeedTree/SpeedTree Modeler v10.2.0/samples/Games/Broadleaf/Oak_English_Cluster_Leaf.spm"
LAYERS = HERE.parents[2] / "tools" / "shrubs" / "textures" / "out" / "tree_layers.json"
SHRUB_LAYERS = LAYERS.with_name("leaf_layers.json")
COVERS = LAYERS.parents[1] / "texture_stats.json"

# A habit:
#   form      leader: a trunk to the top, limbs along it, shortening upwards (env: their length along the trunk)
#             spread: a short bole parting into limbs, each order nearly as long as the one it grows on
#   limbs     the limbs of the tallest tree and how many stand at one height
#   angle     the limbs' angle off the trunk, degrees, at the crown's foot and at its top
#   droop     the limbs' bend: + down, - up, and where along a limb it acts ([[0, a], [1, b]])
#   hang      the twigs' bend (a weeping birch's strands), twig: their length (m)
#   crook     how crooked the wood is (an oak is 1)
#   leaf      full: the share of its crown's body the leaves hide from the side, grow: the longest a leaf may be over the
#             real one's (a crown has no more leaves than MOST_LEAVES, so on a tall tree one stands for a few)
#   needles   the leaf is a shoot with its needles; bare: the bare share of a limb
#   shoots    a spruce's limb: the metres between two of its second-order shoots, which clothe it from the trunk to the tip
#   bough     how long the boughs are, a share of their limb
#   stout     how much thicker a limb is than LIMB says; vary: how unequal the limbs are (a share of their length)
#   close     the angle of the boughs and the twigs, a share of the usual; crest: how much denser the limbs stand at the top
SPECIES = {
    "bet_pen": dict(form="leader", limbs=(64, 1), angle=(62, 28), env=[[0, 0.75], [0.25, 1], [0.6, 0.8], [1, 0.22]],
                    droop=(0.03, [[0, -0.6], [0.5, 0.2], [1, 2.2]]), hang=0.34, twig=1.25, crook=0.6, stem=0.4, full=0.68, grow=2.2),
    "que_rob": dict(form="leader", limbs=(38, 1), angle=(64, 30), env=[[0, 0.9], [0.3, 1], [0.7, 0.8], [1, 0.35]],
                    droop=(-0.02, [[0, -0.4], [1, 1]]), hang=0.0, twig=0.6, crook=1.15, stem=0.5, full=0.8, grow=1.9),
    "bet_pub": dict(form="leader", limbs=(58, 1), angle=(64, 30), env=[[0, 0.85], [0.35, 1], [0.7, 0.85], [1, 0.4]],
                    droop=(-0.02, [[0, 0.3], [1, 1]]), hang=0.02, twig=0.9, crook=0.9, stem=0.6, full=0.74, grow=2.7),
    "pin_syl": dict(form="leader", limbs=(60, 4), angle=(84, 40), env=[[0, 0.8], [0.3, 1], [0.7, 0.85], [1, 0.35]],
                    droop=(-0.014, [[0, -0.7], [0.4, 0.5], [1, 1.2]]), hang=-0.05, twig=0.55, crook=0.9, stem=0.25, full=0.72, grow=1.7,
                    bare=0.2, bough=0.56, stout=1.4, vary=0.22, needles=True),
    "pic_abi": dict(form="leader", limbs=(330, 5), angle=(104, 58), env=[[0, 1], [0.5, 0.56], [1, 0.06]],
                    droop=(0.018, [[0, 1.4], [0.5, 0.5], [1, -3.2]]), hang=0.16, twig=0.6, crook=0.3, stem=0.06, full=0.8, grow=2.7,
                    shoots=0.4, stout=0.7, needles=True),
    "pop_tre": dict(form="leader", limbs=(48, 1), angle=(62, 34), env=[[0, 0.7], [0.35, 1], [0.7, 0.75], [1, 0.3]],
                    droop=(-0.02, [[0, 0.2], [1, 1]]), hang=0.0, twig=0.75, crook=0.9, stem=0.2, sway=[[0, 0], [0.4, 1], [0.7, 0.6], [1, 0.25]],
                    full=0.7, grow=1.8),
    "car_bet": dict(form="spread", limbs=(16, 2), angle=(40, 18), rise=0.55, droop=(0.02, [[0, 0], [1, 1]]), hang=0.02,
                    twig=0.75, crook=0.8, full=0.86, grow=2.1),
    "ace_pla": dict(form="spread", limbs=(14, 2), angle=(50, 20), rise=0.5, droop=(-0.03, [[0, 0], [1, 1]]), hang=0.0,
                    twig=0.8, crook=0.8, full=0.86, grow=1.6),
    "til_cor": dict(form="leader", limbs=(50, 1), angle=(70, 26), env=[[0, 0.95], [0.3, 1], [0.65, 0.8], [1, 0.3]],
                    droop=(0.0, [[0, -1], [0.5, 0.6], [1, 1]]), hang=0.05, twig=0.9, crook=0.8, stem=0.35, full=0.86, grow=2.9),
    "fra_exc": dict(form="spread", limbs=(11, 2), angle=(44, 18), rise=0.5, droop=(-0.05, [[0, -0.6], [0.6, 0.6], [1, 1.6]]),
                    hang=-0.05, twig=0.8, crook=0.7, full=0.68, grow=1.25),
    "ulm_lae": dict(form="spread", limbs=(13, 2), angle=(46, 18), rise=0.48, droop=(0.02, [[0, -0.4], [1, 1]]), hang=0.08,
                    twig=0.85, crook=1.0, full=0.8, grow=2.25),
    "ulm_min": dict(form="leader", limbs=(48, 1), angle=(52, 24), env=[[0, 0.75], [0.35, 1], [0.7, 0.8], [1, 0.3]],
                    droop=(-0.02, [[0, 0], [1, 1]]), hang=0.0, twig=0.7, crook=0.9, stem=0.5, full=0.82, grow=2.3),
    "sor_auc": dict(form="spread", limbs=(9, 1), angle=(34, 18), rise=0.5, droop=(0.01, [[0, 0], [1, 1]]), hang=0.0, twig=0.5,
                    crook=0.7, full=0.68, grow=1.3),
    "aln_glu": dict(form="leader", limbs=(56, 1), angle=(72, 34), env=[[0, 0.9], [0.25, 1], [0.6, 0.75], [1, 0.2]],
                    droop=(-0.01, [[0, 0], [1, 1]]), hang=0.0, twig=0.75, crook=0.8, stem=0.35, full=0.78, grow=1.8),
    "sal_alb": dict(form="spread", limbs=(12, 3), angle=(42, 16), rise=0.28, droop=(-0.01, [[0, -0.5], [1, 1]]), hang=0.1,
                    twig=1.1, crook=0.9, full=0.74, grow=2.8),
    "sal_fra": dict(form="spread", limbs=(12, 3), angle=(52, 20), rise=0.28, droop=(0.0, [[0, -1], [1, 1]]), hang=0.1, twig=1.0,
                    crook=1.1, full=0.76, grow=2.6),
    "pop_nig": dict(form="spread", limbs=(12, 2), angle=(44, 18), rise=0.5, droop=(-0.05, [[0, 0], [1, 1]]), hang=0.0, twig=0.9,
                    crook=1.1, full=0.74, grow=2.5),
    "pop_alb": dict(form="spread", limbs=(13, 2), angle=(50, 20), rise=0.42, droop=(-0.03, [[0, 0], [1, 1]]), hang=0.0, twig=0.9,
                    crook=1.0, full=0.76, grow=2.352),
    "pop_can": dict(form="leader", limbs=(46, 1), angle=(48, 20), env=[[0, 0.9], [0.3, 1], [0.65, 0.8], [1, 0.35]],
                    droop=(-0.05, [[0, 0], [1, 1]]), hang=0.0, twig=1.0, crook=0.6, stem=0.3, full=0.74, grow=2.2),
    "rob_pse": dict(form="spread", limbs=(10, 1), angle=(40, 20), rise=0.55, droop=(0.0, [[0, -0.5], [1, 1]]), hang=0.0, twig=0.6,
                    crook=1.35, full=0.6, grow=1.3),
    "ace_neg": dict(form="spread", limbs=(8, 3), angle=(44, 20), rise=0.16, droop=(0.03, [[0, -0.6], [1, 1]]), hang=0.02,
                    twig=0.8, crook=1.15, full=0.74, grow=2.1),
    "ace_pse": dict(form="spread", limbs=(14, 2), angle=(52, 20), rise=0.48, droop=(-0.02, [[0, 0], [1, 1]]), hang=0.0, twig=0.8,
                    crook=0.9, full=0.86, grow=1.9),
    "aes_hip": dict(form="spread", limbs=(16, 2), angle=(54, 18), rise=0.5, droop=(0.0, [[0, 1.6], [0.5, 0], [1, -2.5]]),
                    hang=-0.1, twig=0.75, crook=0.7, full=0.9, grow=1.9),
    "que_rub": dict(form="spread", limbs=(12, 2), angle=(52, 22), rise=0.5, droop=(-0.02, [[0, 0], [1, 1]]), hang=0.0, twig=0.85,
                    crook=0.8, full=0.82, grow=1.7),
    "fra_pen": dict(form="spread", limbs=(11, 2), angle=(48, 20), rise=0.45, droop=(-0.02, [[0, 0], [1, 1]]), hang=0.0, twig=0.75,
                    crook=0.9, full=0.7, grow=1.25),
    "mal_dom": dict(form="spread", limbs=(11, 3), angle=(58, 30), rise=0.42, droop=(0.03, [[0, -0.8], [1, 1.2]]), hang=0.02,
                    twig=0.45, crook=1.5, full=0.76, grow=1.9),
    "pyr_com": dict(form="leader", limbs=(38, 1), angle=(54, 24), env=[[0, 0.9], [0.35, 1], [0.7, 0.75], [1, 0.3]],
                    droop=(0.0, [[0, -1], [0.5, 0.5], [1, 1.5]]), hang=0.02, twig=0.5, crook=1.3, stem=0.7, full=0.76, grow=2.1),
    "t_pru_cer": dict(form="spread", limbs=(11, 2), angle=(52, 26), rise=0.34, droop=(0.02, [[0, -0.6], [1, 1]]), hang=0.06,
                      twig=0.5, crook=0.9, full=0.74, grow=2.9),
    "pru_dom": dict(form="spread", limbs=(11, 2), angle=(40, 20), rise=0.34, droop=(0.0, [[0, 0], [1, 1]]), hang=0.0, twig=0.45,
                    crook=1.1, full=0.72, grow=1.6),
    "jug_reg": dict(form="spread", limbs=(12, 2), angle=(58, 24), rise=0.42, droop=(0.0, [[0, 0.6], [1, -1]]), hang=0.0, twig=0.6,
                    crook=0.9, full=0.8, grow=2.0),
}
# What differs in a tree that grew among others of its height: one trunk to the top whatever the species does in the open,
# its lower limbs shed, less wood.
STAND = dict(stand=True, form="leader", env=[[0, 0.55], [0.35, 1], [0.7, 0.8], [1, 0.35]])
# The Lombardy poplar's: every limb and twig of it climbs along a straight trunk to a pointed top.
LOMBARDY = dict(form="leader", limbs=(80, 1), angle=(19, 11), env=[[0, 0.8], [0.3, 1], [0.7, 0.8], [1, 0.3]], crook=0.4, stem=0.1,
                droop=(-0.03, [[0, 0.5], [1, 1]]), close=0.55, crest=1.8)
# model: species, height, crown's width, crown's foot, the trunk's diameter at breast height (m), seed and what differs.
# The trunk is a twentieth to a thirtieth of the height in the open (the photographs of solitary trees), a fortieth while
# the tree is young, a sixtieth to an eightieth in a stand (STAND).
SIZES = {
    "bet_pen_st1": ("bet_pen", 24, 8.0, 6.5, 0.55, 11), "bet_pen_st2": ("bet_pen", 15, 6.6, 2.6, 0.40, 12),
    "bet_pen_st3": ("bet_pen", 8, 3.6, 1.1, 0.17, 13), "bet_pen_st4": ("bet_pen", 23, 5.6, 11.0, 0.29, 14, STAND),
    "bet_pub_st1": ("bet_pub", 17, 8.2, 3.2, 0.42, 21), "bet_pub_st2": ("bet_pub", 8, 4.4, 0.9, 0.17, 22),
    "pin_syl_st1": ("pin_syl", 27, 5.6, 17.5, 0.36, 31, STAND), "pin_syl_st2": ("pin_syl", 24, 10.0, 8.5, 0.68, 32),
    "pin_syl_st3": ("pin_syl", 15, 6.4, 5.0, 0.46, 33),
    "pin_syl_st4": ("pin_syl", 8, 4.6, 0.8, 0.22, 34, dict(limbs=(62, 5), angle=(78, 34), bare=0.1, stout=1, vary=0.12,
                                                                  env=[[0, 1], [0.3, 0.95], [0.7, 0.55], [1, 0.16]])),
    "pic_abi_st1": ("pic_abi", 27, 8.0, 2.4, 0.62, 41), "pic_abi_st2": ("pic_abi", 15, 5.8, 0.9, 0.36, 42),
    "pic_abi_st3": ("pic_abi", 7.5, 3.6, 0.4, 0.15, 43, dict(angle=(86, 50))),
    "pop_tre_st1": ("pop_tre", 22, 7.6, 8.0, 0.56, 51), "pop_tre_st2": ("pop_tre", 14, 5.6, 3.8, 0.32, 52),
    "pop_tre_st3": ("pop_tre", 7.5, 3.2, 1.6, 0.13, 53),
    "car_bet_st1": ("car_bet", 19, 12.0, 3.6, 0.62, 61), "car_bet_st2": ("car_bet", 12, 8.0, 1.9, 0.38, 62),
    "car_bet_st3": ("car_bet", 7, 4.6, 0.9, 0.16, 63),
    "ace_pla_st1": ("ace_pla", 22, 14.0, 4.6, 0.80, 71), "ace_pla_st2": ("ace_pla", 14, 9.6, 3.0, 0.46, 72),
    "ace_pla_st3": ("ace_pla", 7.5, 5.0, 1.7, 0.18, 73),
    "til_cor_st1": ("til_cor", 24, 13.0, 3.6, 0.95, 81), "til_cor_st2": ("til_cor", 14, 8.6, 2.1, 0.50, 82),
    "til_cor_st3": ("til_cor", 7.5, 4.6, 1.2, 0.19, 83),
    "fra_exc_st1": ("fra_exc", 23, 13.0, 6.5, 0.80, 91), "fra_exc_st2": ("fra_exc", 14, 8.6, 3.8, 0.42, 92),
    "fra_exc_st3": ("fra_exc", 7.5, 4.0, 1.9, 0.16, 93),
    "ulm_lae_st1": ("ulm_lae", 23, 15.5, 5.0, 0.90, 101), "ulm_lae_st2": ("ulm_lae", 14, 9.8, 2.6, 0.50, 102),
    "ulm_lae_st3": ("ulm_lae", 7.5, 5.4, 1.3, 0.18, 103),
    "ulm_min_st1": ("ulm_min", 14, 8.4, 2.2, 0.48, 111), "ulm_min_st2": ("ulm_min", 7.5, 4.6, 0.7, 0.17, 112),
    "sor_auc_st1": ("sor_auc", 9.5, 5.8, 2.0, 0.24, 121), "sor_auc_st2": ("sor_auc", 5.5, 3.2, 0.9, 0.11, 122),
    "aln_glu_st1": ("aln_glu", 21, 8.6, 5.0, 0.64, 131), "aln_glu_st2": ("aln_glu", 14, 6.6, 2.6, 0.42, 132),
    "aln_glu_st3": ("aln_glu", 7.5, 3.8, 0.9, 0.16, 133),
    "sal_alb_st1": ("sal_alb", 22, 16.5, 3.0, 1.20, 141), "sal_alb_st2": ("sal_alb", 13.5, 11.6, 2.3, 0.68, 142),
    "sal_alb_st3": ("sal_alb", 7.5, 5.6, 1.9, 0.22, 143),
    "sal_fra_st1": ("sal_fra", 18, 16.6, 2.8, 1.00, 151), "sal_fra_st2": ("sal_fra", 11.4, 10.1, 1.4, 0.60, 152),
    "sal_fra_st3": ("sal_fra", 7, 6.4, 1.2, 0.20, 153),
    "pop_nig_st1": ("pop_nig", 27, 15.5, 5.5, 1.20, 161), "pop_nig_st2": ("pop_nig", 15, 9.2, 3.1, 0.58, 162),
    "pop_nig_st3": ("pop_nig", 8, 4.2, 1.6, 0.20, 163),
    # (The Lombardy poplar: the planted column of the towns and roads.)
    "pop_nig_st4": ("pop_nig", 26, 4.8, 2.2, 0.85, 164, LOMBARDY),
    "pop_nig_st5": ("pop_nig", 13, 2.6, 1.0, 0.36, 165, dict(LOMBARDY, twig=0.6)),
    "pop_alb_st1": ("pop_alb", 25, 17.0, 5.0, 1.10, 171), "pop_alb_st2": ("pop_alb", 14, 10.0, 2.7, 0.55, 172),
    "pop_alb_st3": ("pop_alb", 7.5, 5.3, 1.4, 0.19, 173),
    "pop_can_st1": ("pop_can", 29, 16.0, 8.0, 1.10, 181), "pop_can_st2": ("pop_can", 16, 9.0, 4.2, 0.56, 182),
    "pop_can_st3": ("pop_can", 8, 4.2, 1.9, 0.19, 183),
    "rob_pse_st1": ("rob_pse", 19, 11.0, 6.0, 0.72, 191), "rob_pse_st2": ("rob_pse", 12, 7.8, 3.2, 0.40, 192),
    "rob_pse_st3": ("rob_pse", 7, 4.6, 1.6, 0.16, 193),
    "ace_neg_st1": ("ace_neg", 13.9, 10.6, 2.0, 0.55, 201), "ace_neg_st2": ("ace_neg", 9.0, 7.6, 1.9, 0.29, 202),
    "ace_neg_st3": ("ace_neg", 7.2, 6.0, 1.5, 0.22, 203),
    "ace_pse_st1": ("ace_pse", 24, 15.5, 4.8, 0.95, 211), "ace_pse_st2": ("ace_pse", 14, 9.6, 2.8, 0.50, 212),
    "ace_pse_st3": ("ace_pse", 7.5, 5.0, 1.6, 0.18, 213),
    "aes_hip_st1": ("aes_hip", 21, 14.5, 3.2, 1.00, 221), "aes_hip_st2": ("aes_hip", 13, 9.6, 2.1, 0.56, 222),
    "aes_hip_st3": ("aes_hip", 7, 5.2, 1.6, 0.21, 223),
    "que_rub_st1": ("que_rub", 23, 15.5, 4.4, 0.85, 231), "que_rub_st2": ("que_rub", 14, 10.4, 3.7, 0.48, 232),
    "que_rub_st3": ("que_rub", 7.5, 5.0, 1.5, 0.18, 233),
    "fra_pen_st1": ("fra_pen", 18, 12.0, 4.4, 0.62, 241), "fra_pen_st2": ("fra_pen", 12, 8.2, 2.6, 0.38, 242),
    "fra_pen_st3": ("fra_pen", 7, 4.4, 1.6, 0.16, 243),
    "mal_dom_st1": ("mal_dom", 7.1, 7.7, 1.5, 0.32, 251), "mal_dom_st2": ("mal_dom", 7.4, 7.0, 1.6, 0.34, 252),
    "mal_dom_st3": ("mal_dom", 4.4, 4.6, 0.9, 0.16, 253),
    "pyr_com_st1": ("pyr_com", 14, 8.6, 2.6, 0.52, 761), "pyr_com_st2": ("pyr_com", 8, 5.0, 1.5, 0.26, 262),
    "t_pru_cer_st1": ("t_pru_cer", 6, 5.8, 1.1, 0.20, 271), "t_pru_cer_st2": ("t_pru_cer", 4, 3.8, 0.8, 0.12, 272),
    "pru_dom_st1": ("pru_dom", 7, 5.8, 1.2, 0.22, 281), "pru_dom_st2": ("pru_dom", 4.6, 3.6, 0.8, 0.13, 282),
    "jug_reg_st1": ("jug_reg", 14.8, 13.0, 1.8, 0.62, 291), "jug_reg_st2": ("jug_reg", 8, 7.6, 1.8, 0.28, 292),
    # The trees of a closed stand: a tall clean bole, a narrow crown high up, a trunk a seventieth of the height.
    "bet_pen_st5": ("bet_pen", 14, 3.8, 6.2, 0.16, 15, STAND), "bet_pub_st3": ("bet_pub", 16, 4.6, 7.2, 0.20, 23, STAND),
    "pin_syl_st5": ("pin_syl", 16, 4.2, 9.0, 0.22, 35, STAND), "pic_abi_st4": ("pic_abi", 26, 5.8, 8.5, 0.37, 44, dict(STAND, limbs=(200, 5))),
    "pop_tre_st4": ("pop_tre", 21, 5.2, 11.5, 0.27, 54, STAND), "pop_tre_st5": ("pop_tre", 13, 3.8, 6.0, 0.15, 55, STAND),
    "car_bet_st4": ("car_bet", 19, 7.4, 7.0, 0.29, 64, STAND), "ace_pla_st4": ("ace_pla", 21, 7.2, 9.8, 0.31, 74, STAND),
    "ace_pla_st5": ("ace_pla", 13, 5.0, 5.6, 0.17, 75, STAND), "til_cor_st4": ("til_cor", 23, 7.4, 9.8, 0.35, 84, STAND),
    "fra_exc_st4": ("fra_exc", 22, 7.4, 11.2, 0.32, 94, STAND), "aln_glu_st4": ("aln_glu", 20, 5.8, 9.5, 0.29, 134, STAND),
    "aln_glu_st5": ("aln_glu", 13, 4.2, 5.8, 0.17, 135, STAND), "rob_pse_st4": ("rob_pse", 18, 6.4, 9.0, 0.27, 194, STAND),
    "que_rob_st6": ("que_rob", 22, 8.6, 9.8, 0.40, 6, STAND), "que_rob_st7": ("que_rob", 14, 5.6, 5.8, 0.20, 7, STAND),
}
# The most leaves of a tree to a height (m).
MOST_LEAVES = ((6, 14000), (9, 22000), (12, 30000), (18, 44000), (100, 56000))

# Leaves stand in rows on their twigs, one before another: how many times more a crown needs than scattered ones.
CLUMPED = 1.6


def leaf_of(species):
    """A species' leaf: its length and width (m, the box of its layers' mean) and the layers' mean cover of the box."""
    data = json.loads(LAYERS.read_text(encoding="utf-8"))
    if species not in data["species"]:  # (A shrub's: its first leaf's square.)
        shrubs = json.loads(SHRUB_LAYERS.read_text(encoding="utf-8"))
        layer = shrubs["layers"][shrubs["species"][species]["a"]]
        long_leaf, wide_leaf = (x / 1000 for x in layer["box_mm"])
        return long_leaf, wide_leaf, json.loads(COVERS.read_text(encoding="utf-8"))["leaf_cover"][layer["name"]]
    row = data["species"][species]
    first, last = row["leaf_a"], row["leaf_b"]
    boxes = [v["box_mm"] for v in data["leaf_layer_info"].values() if first <= v["index"] <= last]
    cover = data["leaf_cover"]
    covers = [cover[k] if isinstance(cover, dict) else cover[int(k)] for k in _cover_keys(data, first, last)]
    if not boxes:  # (The cherry's layers are the shrub's, told by the leaf alone.)
        return row["element"]["length"], row["element"]["width"], 0.45
    return sum(b[0] for b in boxes) / len(boxes) / 1000, sum(b[1] for b in boxes) / len(boxes) / 1000, sum(covers) / max(len(covers), 1)


def _cover_keys(data, first, last):
    if isinstance(data["leaf_cover"], dict):
        return [k for k, v in data["leaf_layer_info"].items() if first <= v["index"] <= last and k in data["leaf_cover"]]
    base = data["tree_leaf_first"]
    return [i - base for i in range(first, last + 1) if 0 <= i - base < len(data["leaf_cover"])]


# The turn from a node to the next one, in the Modeler's tenths of a turn back from half the gap between two branches of a
# node: the golden angle.
GOLDEN = 8.82


def turn_of(whorl):
    """The same for whorls: the golden share of the gap between two limbs of one, so that none stands over another."""
    return round(GOLDEN / whorl, 3)


# A limb's diameter at its foot to its length (a limb of five metres is fourteen centimetres thick).
LIMB = 0.028


def branches(source, parent, parent_len, count, whorl, first, last, length, along, angle, angle_along, crook, radius, turn,
             sides, segments, gravity=0.0, bend=None, spread=0.3, weld=True, variance=0.1, jink=0.28, flowing=False):
    """A generator of `count` branches a parent of `parent_len` metres: their length a share of it, `segments` a branch.
    `flowing`: the heavy limbs, which turn over their whole length and have no straight stretch between two elbows."""
    stretch = parent_len / FOOT * (last - first)
    out = {
        "from": source, "parent": parent,
        "Generation:Interval:Frequency": round(10 * max(count / whorl, 0.5) / max(stretch, 0.05), 3),
        "Generation:Interval:Count": whorl, "Generation:First": first, "Generation:Last": last,
        "Generation:Interval:Spread": spread, "Generation:Interval:Spiral": turn,
        "Spine:Length:Absolute": 0,
        "Spine:Length:+ % of parent": {"value": round(length, 4), "variance": round(variance * length, 4), "parent": along},
        "Spine:Orientation:Start angle": {"value": round(angle / 180, 4), "variance": round(0.14 * angle / 180, 4), "parent": angle_along},
        "Spine:Noise:Early:Amount": round((0.35 if flowing else 0.55) * crook, 3),
        "Spine:Noise:Late:Amount": {"value": round((0.6 if flowing else 1.1) * crook, 3), "variance": round(0.2 * crook, 3)},
        "Spine:Noise:Late:Turbulence": 0.7,
        "Spine:Shape:Zigzag:Intensity": round((0.1 if flowing else 0.22) * crook, 3),
        "Spine:Shape:Gravity": {"value": gravity, "variance": round(0.15 * abs(gravity) + 0.01, 4), "profile": bend or [[0, 0.2], [1, 1]]},
        "Skin:Radius:+ % of parent": {"value": radius, "variance": round(0.1 * radius, 3)},
        "Segments:Radial:Absolute": sides, "Segments:Radial: + Relative": 0,
        "Segments:Length:Absolute": segments, "Segments:Length: + Relative": 0, "Segments:Length:Optimization": 0 if flowing else 0.85,
        "Physics:Bones": 1, "Materials:Branch:0:Material": "Bark",
    }
    if jink and not flowing:
        out["Spine:Jink:Amount"] = {"value": round(jink * crook, 3), "variance": round(0.15 * crook, 3)}
    if not weld:
        out["Skin:Welding:Enabled"] = False
    return out


def twigs(parent, parent_len, count, first, length, hang, crook, turn, share=0.04):
    stretch = parent_len / FOOT * (1 - first)
    strand = abs(hang) > 0.1
    return {
        "from": "___Branches/__Little", "parent": parent,
        "Generation:Interval:Frequency": {"value": round(10 * count / max(stretch, 0.05), 3), "profile": [[0, 0.6], [1, 1.4]]},
        "Generation:Interval:Count": 1, "Generation:First": first, "Generation:Last": 1,
        "Generation:Interval:Spread": 0.8, "Generation:Interval:Spiral": turn,
        "Spine:Length:Absolute": {"value": round(length / FOOT, 3), "variance": round(0.25 * length / FOOT, 3)},
        "Spine:Length:+ % of parent": {"value": round(share, 4), "variance": round(0.25 * share, 4)},
        "Spine:Orientation:Start angle": {"value": 0.27, "variance": 0.1},
        "Spine:Noise:Late:Amount": {"value": round(1.0 * crook, 3), "variance": 0.3},
        "Spine:Shape:Gravity": {"value": hang, "variance": round(0.2 * abs(hang) + 0.01, 4), "profile": [[0, 0.4], [1, 1]]},
        "Skin:Radius:+ % of parent": 0.5, "Skin:Welding:Enabled": False,
        "Segments:Radial:Absolute": 3, "Segments:Radial: + Relative": 0,
        "Segments:Length:Absolute": 3 if strand and length < 1 else 2, "Segments:Length: + Relative": 0,
        "Segments:Length:Optimization": 0.6 if strand and length < 1 else 1,
        "Materials:Branch:0:Material": "Bark", "Physics:Bones": 1,
    }


def leaves(parent, size, internode, first, lay=None):
    """`lay`: how a needled shoot lies on its parent - `align`, its lean forward along it, `sky`, how flat it lies."""
    out = {
        "from": "___Leaves/__Alternating", "parent": parent,
        "Leaves:Size": {"value": round(size / FOOT, 4), "variance": round(0.18 * size / FOOT, 4)},
        "Leaves:Type:0:Material": "Leaf", "Leaves:Type:0:Mesh": "cutout",
        "Generation:Phyllotaxy:Nodes:Internode length": round(internode / FOOT, 4),
        "Generation:Phyllotaxy:Nodes:Spread": 0.5, "Generation:Phyllotaxy:Nodes:Spiral": 0.4, "Generation:First": first,
        "Local Orientation:Sky influence": {"value": 0.3, "variance": 0.25}, "Local Orientation:Align": {"value": 0.35, "variance": 0.3},
        "Final Adjustments:Up": {"variance": 0.15}, "Final Adjustments:Right": {"variance": 0.15},
        "Final Adjustments:Out": {"variance": 0.18},
    }
    if lay:
        out["Local Orientation:Sky influence"] = {"value": lay["sky"], "variance": 0.12}
        out["Local Orientation:Align"] = {"value": lay["align"], "variance": 0.1}
        for side in ("Up", "Right", "Out"):
            out[f"Final Adjustments:{side}"] = {"variance": 0.06}
    return out


def habit(model):
    """A model's habit: its species' and what differs."""
    own, differs = SPECIES[SIZES[model][0]], SIZES[model][6] if len(SIZES[model]) > 6 else {}
    if differs.get("stand") and own["form"] == "spread":
        differs = dict(differs, limbs=(34, 1), angle=(54, 26), stem=0.35 * own["crook"])
    elif differs.get("stand"):
        differs = dict(differs, env=own["env"])
    # (Its crown is thinner than one in the light.)
    return dict(own, **differs, **({"full": 0.9 * own["full"]} if differs.get("stand") else {}))


def foliage(model, more=1.0):
    """How many leaves the model wears and how long one is (m): the crown's side hidden as far as the habit says, by leaves
    turned every way, `more` times as large."""
    species, height, width, foot = SIZES[model][:4]
    h = habit(model)
    long_leaf, wide_leaf, cover = leaf_of(species)
    side = 0.72 * width * (height - foot)
    one = wide_leaf / long_leaf * max(cover, 0.15)
    need = 2 * CLUMPED * side * -math.log(1 - h["full"]) / one
    most = next(n for top, n in MOST_LEAVES if height <= top) * (0.65 if h.get("stand") else 1)
    size = min(max(1.3 if h["grow"] > 1.4 else 1.05, math.sqrt(need / most) / long_leaf), h["grow"]) * long_leaf
    return int(min(need / (size * size), most)), min(size * more, h["grow"] * long_leaf)


def recipe(model, k):
    """A model's recipe by its habit and the fit's corrections `k` (trunk, limb: lengths; foot: the crown's start; twig: the
    twigs' number; leaf: the leaves' spacing; breast: the trunk)."""
    species, height, width, foot, breast, seed = SIZES[model][:6]
    h = habit(model)
    crook, (limbs, whorl) = h["crook"], h["limbs"]
    count, size = foliage(model, k["size"])
    young = height < 10
    few = min(1.0, (height / 22) ** 0.45)
    lo, hi = h["angle"]
    twig = h["twig"] * (0.62 if young else 1.0)
    more = k["twig"] ** 0.5
    generators = {}
    if h["form"] == "leader":
        trunk = height * k["trunk"]
        first = round(min(max(foot * k["foot"] / trunk, 0.02), 0.85), 3)
        generators["Trunk"] = trunk_of(trunk, breast * k["breast"], h.get("stem", 0.35), first, [0.5, 0.05], seed, h.get("sway"))
        reach = 0.5 * width / math.sin(math.radians(max(lo, 30))) / trunk * k["limb"]
        generators["Limbs"] = branches(
            "___Branches/__Big", "Trunk", trunk, limbs * few, whorl, first, 0.985, reach, h["env"], lo, [[0, 1], [1, round(hi / lo, 3)]],
            crook, round(min(0.6, h.get("stout", 1) * max(0.24, LIMB * 0.8 * trunk * reach / (0.75 * breast))), 3), turn_of(whorl), 4, 5 if young else 6,
            gravity=h["droop"][0], bend=h["droop"][1], spread=0.5 if whorl == 1 else 0.12, variance=h.get("vary", 0.1), flowing=True)
        if "crest" in h:
            often = generators["Limbs"]["Generation:Interval:Frequency"]
            generators["Limbs"]["Generation:Interval:Frequency"] = {"value": often, "profile": [[0, 0.8], [0.6, 1], [1, h["crest"]]]}
        mean = trunk * reach * 0.72
        bare = h.get("bare", 0.2)
        # (A hanging bough turns by a right angle: it takes segments enough to bend and not to break.)
        weeping = h["hang"] > 0.2
        if "shoots" in h:
            # (A spruce's limb is clothed from the trunk to the tip: its shoots stand in two ranks, the shorter the nearer the
            # tip, and the needled shoots lie along them and along the limb itself. Its limbs are many and thin and hidden at
            # the trunk: none is welded to it, five segments bend one, and a young tree's are three-sided.)
            generators["Limbs"].update({"Skin:Welding:Enabled": False, "Segments:Length:Absolute": 5, "Segments:Radial:Absolute": 3 if young else 4})
            generators["Shoots"] = branches(
                "___Branches/__Little", "Limbs", mean, mean / h["shoots"] * more, 1, 0.03, 0.97, 0.34, [[0, 1], [0.5, 0.8], [1, 0.25]],
                55, [[0, 1], [1, 0.8]], crook, 0.35, 0.0, 3, 1, gravity=0.1 * h["hang"], spread=0.3, weld=False, jink=0)
        else:
            generators["Boughs"] = branches(
                "___Branches/__Little", "Limbs", mean, (4.5 if young else 6 if limbs < 90 else 5) * more, 1, bare, 1, h.get("bough", 0.42),
                [[0, 1], [0.6, 0.75], [1, 0.4]], 48 * h.get("close", 1), [[0, 1.1], [1, 0.7]], crook, 0.55, 0.4, 3, 4 if weeping else 3 if young else 2,
                gravity=0.6 * h["hang"], bend=[[0, 0.7], [1, 1]] if weeping else None, spread=0.4, weld=False, jink=0, flowing=weeping)
            generators["Twigs"] = twigs("Boughs", mean * h.get("bough", 0.42) * 0.75, 4 * more, 0.15, twig, h["hang"], crook, 0.6)
            generators["Limb twigs"] = twigs("Limbs", mean, 5 * more, max(0.45, bare), twig, h["hang"], crook, 0.8)
        # (The leader's own last years: its top is as leafy as the limbs', its twigs as short as the crown is narrow there.)
        generators["Top twigs"] = twigs("Trunk", trunk, 14 * few, 0.86, twig, 0.5 * h["hang"], crook, GOLDEN,
                                        share=0.04 * min(1.0, h["env"][-1][1] / 0.2))
        if "shoots" in h:
            # (A spruce's top is a pointed leader: its last shoots stand up from it straight, they do not hang.)
            generators["Top twigs"].update({"Spine:Shape:Gravity": {"value": 0.0, "variance": 0.004},
                                            "Spine:Orientation:Start angle": {"value": 0.3, "variance": 0.05},
                                            "Spine:Noise:Late:Amount": {"value": 0.2, "variance": 0.1},
                                            "Segments:Length:Absolute": 1, "Segments:Length:Optimization": 0})
        for name in ("Twigs", "Limb twigs", "Top twigs") if "close" in h else ():
            generators[name]["Spine:Noise:Late:Amount"] = round(0.6 * crook, 3)
            generators[name]["Spine:Orientation:Start angle"] = {"value": round(0.27 * h["close"], 3), "variance": round(0.1 * h["close"], 3)}
    else:
        trunk = height * h["rise"] * k["trunk"]
        first = round(min(max(0.82 * foot * k["foot"] / trunk, 0.03), 0.8), 3)
        generators["Trunk"] = trunk_of(trunk, breast * k["breast"], h.get("stem", 0.6 * crook), first, [0.68, 0.2], seed, h.get("sway"))
        reach = (0.5 * width / math.sin(math.radians(lo)) / trunk) * 0.62 * k["limb"]
        generators["Limbs"] = branches(
            "___Branches/__Big", "Trunk", trunk, limbs * (0.75 if young else 1), whorl, first, 1.0, reach, [[0, 0.95], [1, 1.1]], lo,
            [[0, 1.12], [0.5, 0.93], [0.85, round(hi / lo, 3)], [1, round(0.4 * hi / lo, 3)]], crook, 0.58, turn_of(whorl), 4 if young else 6, 8 if young else 10,
            gravity=h["droop"][0], bend=h["droop"][1], spread=0.5, flowing=True)
        limb = trunk * reach
        generators["Boughs"] = branches(
            "___Branches/__Big", "Limbs", limb, 5 if young else 6.5, 1, 0.28, 1, 0.66, [[0, 1], [0.5, 1], [1, 0.65]], 45,
            [[0, 1.2], [0.5, 1], [1, 0.6]], crook, 0.62, 1.7, 3, 5 if young else 7, gravity=0.6 * h["droop"][0], bend=h["droop"][1],
            spread=0.3, flowing=True)
        bough = limb * 0.66 * 0.9
        generators["Branchlets"] = branches(
            "___Branches/__Little", "Boughs", bough, (4 if young else 6) * more, 1, 0.2, 1, 0.55, [[0, 1], [1, 0.55]], 55, [[0, 1], [1, 0.8]],
            crook, 0.55, 0.9, 3, 3 if young else 4, gravity=0.6 * h["hang"], spread=0.8, weld=False, flowing=True)
        generators["Twigs"] = twigs("Branchlets", bough * 0.55 * 0.8, 3.6 * more, 0.2, twig, h["hang"], crook, 0.6)
        generators["Bough twigs"] = twigs("Boughs", bough, 4 * more, 0.5, twig, h["hang"], crook, 0.8)
        generators["Limb twigs"] = twigs("Limbs", limb, 9 * more, 0.55, twig, h["hang"], crook, GOLDEN)
    if "Shoots" in generators:
        lay = dict(align=0.5, sky=0.35)
        for name, parent, first in (("Leaves", "Shoots", 0.0), ("Leaves of limbs", "Limbs", 0.1), ("Leaves of top twigs", "Top twigs", 0.06)):
            generators[name] = leaves(parent, size, 0.03 * k["leaf"], first, lay)
        generators["Leaves of the leader"] = leaves("Trunk", size, 0.03 * k["leaf"], 0.93, dict(align=0.85, sky=0.2))
    else:
        for name in [g for g in generators if g.lower().endswith("twigs")]:
            generators["Leaves" if name == "Twigs" else "Leaves of " + name.lower()] = leaves(
                name, size, 0.038 * k["leaf"], 0.06)
        # (The youngest wood bears leaves as its twigs do: no bare ends.)
        for name, first in (("Branchlets", 0.35), ("Boughs", 0.72 if h["form"] == "spread" else 0.4), ("Limbs", 0.86)):
            if name in generators:
                generators["Leaves of " + name.lower()] = leaves(name, size, 0.06 * k["leaf"], first)
    generators["Tree"] = {"Random Seeds:Generation": seed}
    return {
        "season": 0.25,
        "meshes": {"Leaf flat": {"Filename": f"leaf_{species}.obj"}},
        "materials": {
            "Bark": {"from": OAK + "::Oak_bark", "SeasonCurve": [[0, 1], [1, 1]],
                     "Color": {"TexFilename": f"../tex/{species}_bark.png"}, "Normal": {"TexFilename": f"../tex/{species}_bark_normal.png"}},
            "Leaf": {"from": OAK + "::Front_01_Summer", "SeasonCurve": [[0, 1], [1, 1]], "CutoutMeshID": "Leaf flat", "Atlas": 2,
                     "VariationAmount": 0, "Color": {"TexFilename": f"../tex/{species}_leaf.png"},
                     "Opacity": {"TexFilename": f"../tex/{species}_leaf_opacity.png"}}},
        "generators": generators,
    }


def trunk_of(length, breast, stem, first, crown, seed, sway=None):
    """The trunk: the roots' flare dies out by a metre and a half, from breast height to the crown (`first`, the share of the
    trunk) it is a post that loses an eighth of its breadth, and up the crown it thins by what its limbs take (`crown`: its
    breadth half way up and at the top). `seed`: the way it bends, which the seed of the tree leaves the same. `sway`: how much of its crookedness it has
    along its length, the species' own (more to the top when left out); an aspen's leader runs out straight."""
    at = min(0.9, 1.3 / length)
    clear = max(first, at + 0.04)
    profile = [[0, 1], [round(at, 4), 0.95], [round(clear, 4), 0.84], [round(0.5 * (clear + 1), 4), crown[0]], [1, crown[1]]]
    return {
        "from": "____Trunks/_Old", "parent": "Tree", "Spine:Length:Absolute": round(length / FOOT, 3),
        "Spine:Noise:Early:Amount": round(0.5 * stem, 3),
        "Spine:Noise:Late:Amount": {"value": round(1.0 * stem, 3), "profile": sway or [[0, 0], [1, 1]]},
        "Spine:Jink:Amount": round(0.2 * stem, 3), "Spine:Noise:Seed": {"value": seed * 7919 % 30000, "variance": 0},
        # (The template's trunk is wrung, which adds to the turn between its nodes and sets the limbs in columns.)
        "Spine:Shape:Twist": 0,
        "Skin:Radius:Absolute": {"value": round(0.5 * breast / 0.95 / FOOT, 4), "profile": profile},
        "Displacement:Flares:Height": round(min(0.3, (0.7 + 0.9 * breast) / length), 4), "Displacement:Flares:Radius": 2.1,
        # (A tile of the bark is some eighty centimetres across on any trunk.)
        "UV Mapping:U:Absolute": max(2, min(4, round(math.pi * breast / 0.8))) - 1,
        "Segments:Length:Absolute": round(max(1.2, min(3.0, length / FOOT / 18)), 2),
        "Segments:Radial:Absolute": 12 if breast > 0.5 else 10 if breast > 0.2 else 8, "Materials:Branch:0:Material": "Bark",
    }


def leaf_mesh(species):
    long_leaf, wide_leaf, _ = leaf_of(species)
    half = 0.5 * wide_leaf / long_leaf
    return (f"# One {species} leaf over its texture's square.\nv {-half:.4f} 0 0\nv {half:.4f} 0 0\nv {half:.4f} 1 0\nv {-half:.4f} 1 0\n"
            "vt 0 1\nvt 1 1\nvt 1 0\nvt 0 0\nf 1/1 2/2 3/3\nf 1/1 3/3 4/4\n")


def capped(model, k):
    return foliage(model, k["size"])[1] >= habit(model)["grow"] * leaf_of(SIZES[model][0])[0] * 0.999


def started(model):
    """The corrections the model's recipe was made with, read back from it (ones where there is none yet): the fit goes on
    from the tree there is."""
    h = habit(model)
    k = dict(trunk=0.97 if h["form"] == "leader" else 1.0, limb=1.0, foot=1.0, twig=1.0, leaf=1.0, size=1.0, breast=1.0)
    file = HERE / "recipes" / f"{model}.json"
    if not file.is_file():
        return k
    was = json.loads(file.read_text(encoding="utf-8"))["generators"]
    share = "Spine:Length:+ % of parent"
    same = set(was) == set(recipe(model, k)["generators"])
    for name, part, key, power in (("trunk", "Trunk", "Spine:Length:Absolute", 1), ("limb", "Limbs", share, 1), ("foot", "Limbs", "Generation:First", 1),
                                   ("twig", "Shoots" if "shoots" in h else "Boughs" if h["form"] == "leader" else "Branchlets", "Generation:Interval:Frequency", 2),
                                   ("size", "Leaves", "Leaves:Size", 1), ("leaf", "Leaves", "Generation:Phyllotaxy:Nodes:Internode length", 1)):
        # (A recipe of another make keeps the tree's measures; its twigs and foliage start anew.)
        if not same and name in ("twig", "size", "leaf"):
            continue
        now = recipe(model, k)["generators"]
        a, b = (g[part][key]["value"] if isinstance(g[part][key], dict) else g[part][key] for g in (was, now))
        k[name] *= (a / b) ** power
    return k


def fit(model, work, out):
    """The model's recipe corrected until the tree has its measures, then kept with its .st9; returns what it came to. The
    best of eight builds is kept when it is near them; another leaves the recipe and the .st9 there were."""
    species, height, width, foot, breast = SIZES[model][:5]
    h, (count, _), opaque = habit(model), foliage(model), leaf_of(species)[2]
    wood = 24000 if height > 18 else 21000 if height > 12 else 17000 if height > 9 else 12500
    wood = wood * 2 // 3 if h.get("stand") else wood
    k = started(model)
    folder = work / model
    folder.mkdir(parents=True, exist_ok=True)
    best = None
    for step in range(8):
        text = recipe(model, k)
        file = folder / f"{model}.json"
        file.write_text(json.dumps(text, indent=1), encoding="utf-8")
        st9 = build_st.build(file, folder, folder, quiet=True)
        m = st9_mesh.measure(st9, opaque)
        off = (abs(m["height"] / height - 1) / 0.04, abs(m["width"] / width - 1) / 0.07, abs(m["foot"] - foot) / (0.05 * height),
               max(m["leaves"] / count - 1.05, (0.92 if m["hidden"] < h["full"] - 0.05 else 0.75) - m["leaves"] / count, 0) / 0.05, max(m["wood"] / wood - 1, 0.75 - m["wood"] / wood, 0) / 0.04,
               abs(m["breast"] / breast - 1) / 0.08, 0.0 if capped(model, k) and m["hidden"] < h["full"] else abs(m["hidden"] - h["full"]) / 0.05)
        score = max(off)
        if best is None or score < best[0]:
            best = (score, text, m, st9.read_bytes())
        if score <= 1.0:
            break
        dh, dw = height / m["height"], width / m["width"]
        k["trunk"] *= dh ** 0.9
        k["breast"] = min(1.3, max(0.75, k["breast"] * breast / max(m["breast"], 0.01)))
        k["limb"] *= (dw / dh) ** 0.8
        k["foot"] = min(2.0, max(0.15, k["foot"] + 0.7 * (foot - m["foot"]) / foot))
        turn = min(2.2, max(0.45, 0.92 * wood / m["wood"])) if not 0.8 < m["wood"] / wood <= 1.0 else 1.0
        k["twig"] *= turn
        k["size"] *= min(1.3, max(0.75, math.sqrt(math.log(1 - h["full"]) / math.log(1 - min(m["hidden"], 0.97)))))
        k["leaf"] *= min(2.5, max(0.4, m["leaves"] * turn / (0.95 * count)))
    score, text, m, data = best
    said = (f"{m['height']:.1f}/{height} m, crown {m['width']:.1f}/{width} from {m['foot']:.1f}/{foot}, trunk "
            f"{100 * m['breast']:.0f}/{100 * breast:.0f} cm, {100 * m['bole']:.0f} under the crown, wood {m['wood']}/{wood}, "
            f"leaves {m['leaves']}/{count} of {m['leaf']:.2f} m, {m['hidden'] * 100:.0f}/{h['full'] * 100:.0f} % hidden, "
            f"bones {m['bones']}, {len(data) / 1048576:.0f} MB, {step + 1} builds")
    if score > 1.5 or m["wood"] > 25000:
        raise ValueError(f"does not fit: {said}")
    (HERE / "recipes" / f"{model}.json").write_text(json.dumps(text, separators=(",", ":")) + "\n", encoding="utf-8")
    (out / f"{model}.st9").write_bytes(data)
    return f"{model}: {said}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("work", type=Path)
    parser.add_argument("--only", default="")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    only = [x for x in args.only.split(",") if x]
    out = args.out or args.work / "out"
    out.mkdir(parents=True, exist_ok=True)
    (HERE / "recipes").mkdir(exist_ok=True)
    models = [m for m in SIZES if not only or m in only or SIZES[m][0] in only]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        tasks = {pool.submit(fit, m, args.work, out): m for m in models}
        failed = 0
        for task in concurrent.futures.as_completed(tasks):
            try:
                print(task.result(), flush=True)
            except (Exception, SystemExit) as error:
                failed += 1
                print(f"{tasks[task]}: FAILED {error}", flush=True)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
