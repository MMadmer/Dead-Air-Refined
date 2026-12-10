# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The new trees' leaf and needle sources, per species (leaf_layers.py builds the layers from them).

Species ids, their leaf kind and their real sizes are tools/shrubs/textures/tree_leaf_botany.py's (TREES, ORDER,
SHARED); a compound or palmate leaf's layout is tree_leaf_botany.py's too (COMPOUND, PALMATE).
This file says where each species' leaves come from:

- a leaf of a Grove twig atlas (`g(atlas, box)`: the atlas's pixels, x0 y0 x1 y1; the leaf is the covered part with
  the most pixels inside the box; its petiole and its tip are found on the picture);
- a scan or a photograph on a plain ground (`scan(dir, box)`: WORK/textures/leaf/downloads/<dir>/source.json names
  the file, its source and its licence).

Per species:
- leaves: the simple (or lobed) leaves, each a layer (<sid>_a, _b, _c, ...);
- leaflets: a compound or palmate leaf's leaflets, each a layer (<sid>_leaflet, _leaflet_b, ...); the whole leaves
  <sid>_a and _b are composed of them along the rachis (or fanned from the petiole) by COMPOUND / PALMATE;
- needles: a conifer's needles or needle pairs (not layers themselves); the tufts <sid>_a and _b are composed of them
  round a stretch of shoot (`tufts`: the shoot's length in cm, needle groups per cm, their angle from the shoot);
- spec: gloss (upper side, 0..1), under (the underside's luminance over the upper side's), veins (impressed,
  raised, flat: the relief made where the source has none), trans (the lamina's transmission, README_leaf.md B);
- recolour: 'jul' gives the master set's base colour the species' July leaf colour (tree_photo_colours.json) over
  the source's luminance, for a source photographed in its autumn colours;
- proxy: the species the source really is, where it is not the species' own.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'shrubs', 'textures'))
import tree_leaf_botany as TB  # noqa: E402

TWIGS = r'D:\Programs\The Grove - Twigs'
LICENCE_GROVE = 'The Grove - Twigs (commercial library, used under its licence with The Grove)'

# Atlas: folder, the twig's .blend (build/clusters.json's key), upper side, underside, relief.
ATLAS = {
    'ash': ('Ash Twig', 'AshTwig', 'AshTop.png', 'AshBottom.png', None),
    'aspen': ('AspenTwig', 'AspenTwig', 'AspenTop.png', 'AspenBottom.png', None),
    'bird_cherry': ('Bird Cherry Twig', 'BirdCherryTwig', 'BirdCherryTop.png', 'BirdCherryBottom.png', None),
    'alder': ('Black AlderTwig Release 2', 'BlackAlderTwig2', 'BlackAlderTop.png', 'BlackAlderBottom.png', None),
    'cap_maple': ('CappadocianMapleTwig', 'CappadocianMapleTwig', 'CappadocianMapleTop.png',
                  'CappadocianMapleBottom.png', None),
    'linden': ('CommonLindenTwig', 'CommonLindenTwig', 'CommonLindenTop.png', 'CommonLindenBottom.png',
               'CommonLindenTopBump.png'),
    'oak': ('EuropeanOakTwig', 'OakEuropeanTwig', 'OakEuropeanTop.png', 'OakEuropeanBottom.png',
            'OakEuropeanTopBump.png'),
    'elm': ('FieldElmTwig', 'FieldElmTwig', 'FieldElmTop.png', 'FieldElmBottom.png', 'FieldElmBump.png'),
    'grey_poplar': ('GreyPoplarTwig', 'GreyPoplarTwig', 'GreyPoplarTop.png', 'GreyPoplarBottom.png', None),
    'birch': ('Paper Birch Twig Release 2', 'PaperBirchTwig', 'PaperBirchSummerTop.png',
              'PaperBirchSummerBottom.png', None),
    'red_oak': ('RedOakTwig', 'RedOakTwig', 'RedOakTop.png', 'RedOakBottom.png', None),
    'pine': ('ScotsPineTwig', 'ScotsPineTwig', 'ScotsPine.png', None, None),
    'sycamore': ('SycamoreMapleFallTwig', 'SycamoreMapleFallTwig', 'SycamoreMapleFallTop.png',
                 'SycamoreMapleFallBottom.png', None),
    'walnut': ('WalnutTwig', 'WalnutTwig', 'WalnutTop.png', 'WalnutBottom.png', 'WalnutBump.png'),
    'fir': ('PacificSilverFirTwig', 'PacificSilverFirTwig', 'PacificSilverFirTop.png', 'PacificSilverFirBottom.png',
            None),
}


def g(atlas, box, **kw):
    folder, blend, top, bottom, bump = ATLAS[atlas]
    return dict(type='grove', key=atlas, atlas=folder, blend=blend, top=top, bottom=bottom, bump=bump, box=box, **kw)


def scan(d, box=None, **kw):
    return dict(type='scan', key=d, dir=d, box=box, **kw)


SPECIES = {
    # ---- Conifers.
    'pin_syl': dict(
        needles=[g('pine', [3564, 1450, 3781, 2591]), g('pine', [2401, 38, 2757, 1510]),
                 g('pine', [632, 1287, 765, 2165]), g('pine', [797, 821, 923, 1970]),
                 g('pine', [2926, 2337, 3317, 3742]), g('pine', [1956, 0, 2166, 1107])],
        tufts=[dict(shoot=8.5, per_cm=6.0, elev=(40, 80), seed=11), dict(shoot=7.0, per_cm=7.0, elev=(30, 72), seed=12)],
        shoot=dict(r_mm=2.6, colour='#6b5a3c'),
        spec=dict(gloss=0.6, under=1.05, veins='flat', trans=0.45)),
    'pic_abi': dict(
        needles=[g('fir', [23, 338, 76, 719]), g('fir', [294, 222, 321, 505]), g('fir', [441, 358, 494, 748]),
                 g('fir', [358, 498, 385, 848]), g('fir', [552, 508, 585, 818])],
        tufts=[dict(shoot=8.0, per_cm=10.0, elev=(50, 88), seed=21), dict(shoot=6.5, per_cm=11.0, elev=(45, 85),
                                                                          seed=22)],
        shoot=dict(r_mm=1.7, colour='#8a5a34'),
        spec=dict(gloss=0.55, under=1.05, veins='flat', trans=0.4),
        proxy='Abies amabilis (Pacific silver fir) needles round a spruce shoot'),
    # ---- Native forest trees.
    'bet_pen': dict(leaves=[g('birch', [616, 563, 1120, 1432]), g('birch', [990, 1175, 1407, 1998]),
                            g('birch', [935, 9, 1574, 1202])],
                    spec=dict(gloss=0.75, under=1.25), proxy='Betula papyrifera'),
    'bet_pub': dict(leaves=[g('birch', [111, 699, 573, 1485]), g('birch', [475, 1355, 832, 1940]),
                            g('birch', [370, 302, 601, 863], clip=[385, 302, 601, 850])],
                    spec=dict(gloss=0.45, under=1.3), proxy='Betula papyrifera'),
    'pop_tre': dict(leaves=[g('aspen', [4, 12, 940, 1665]), g('aspen', [991, 37, 1965, 1692]),
                            g('aspen', [37, 985, 393, 1652]), g('aspen', [1610, 1166, 2380, 2264], note='damaged')],
                    spec=dict(gloss=0.6, under=1.2), proxy='Populus tremuloides (quaking aspen)'),
    'que_rob': dict(leaves=[g('oak', [795, 309, 1702, 1735]), g('oak', [1473, 1364, 2228, 2868]),
                            g('oak', [44, 1679, 451, 2434]), g('oak', [6, 12, 920, 1460])],
                    spec=dict(gloss=0.48, under=1.2)),
    'ace_pla': dict(leaves=[g('cap_maple', [29, 1766, 1460, 3171], up=0.0, refine=False),
                            g('cap_maple', [1445, 1605, 3174, 3203], up=0.0, refine=False),
                            g('cap_maple', [1225, 823, 2328, 1747], up=0.0, refine=False)],
                    spec=dict(gloss=0.7, under=1.12), proxy='Acer cappadocicum'),
    'til_cor': dict(leaves=[g('linden', [341, 547, 1005, 1524]), g('linden', [37, 82, 672, 938]),
                            g('linden', [721, 9, 1192, 572])],
                    spec=dict(gloss=0.55, under=1.35), proxy='Tilia x europaea (common linden)'),
    'fra_exc': dict(leaflets=[g('ash', [21, 1, 390, 1214]), g('ash', [413, 58, 759, 1187]),
                              g('ash', [758, 67, 1084, 1044]), g('ash', [1191, 194, 1449, 959])],
                    spec=dict(gloss=0.5, under=1.2)),
    'ulm_lae': dict(leaves=[g('elm', [1080, 22, 1958, 1640]), g('elm', [1964, 8, 3083, 1996]),
                            g('elm', [1690, 1449, 2391, 2573])],
                    spec=dict(gloss=0.35, under=1.25), proxy='Ulmus minor (field elm)'),
    'ulm_min': dict(leaves=[g('elm', [359, 1856, 1621, 3048]), g('elm', [1690, 1449, 2391, 2573]),
                            g('elm', [99, 968, 492, 1664])],
                    spec=dict(gloss=0.6, under=1.2)),
    # ---- Floodplain and wetland trees.
    'aln_glu': dict(leaves=[g('alder', [2, 25, 919, 1058]), g('alder', [1004, 40, 1831, 1074]),
                            g('alder', [187, 1221, 730, 1884]), g('alder', [1097, 1208, 1668, 1876], note='holed')],
                    spec=dict(gloss=0.85, under=1.12)),
    'pop_alb': dict(leaves=[g('grey_poplar', [53, 51, 1184, 2002]), g('grey_poplar', [2085, 56, 3066, 1878]),
                            g('grey_poplar', [1282, 120, 1955, 1322]), g('grey_poplar', [1686, 1214, 2235, 2029])],
                    spec=dict(gloss=0.45, under=1.7), proxy='Populus x canescens (grey poplar)'),
    # ---- Village, roadside and planted trees.
    'ace_pse': dict(leaves=[g('sycamore', [2098, 1610, 3408, 3397], up=180.0, refine=False),
                            g('sycamore', [1192, 1214, 2529, 2580], up=0.0, refine=False),
                            g('sycamore', [338, 1796, 1600, 3400], up=0.0, refine=False)],
                    spec=dict(dark_veins=True, even=0.6, gloss=0.35, under=1.35), recolour='jul', note='autumn twig: luminance only'),
    'que_rub': dict(leaves=[g('red_oak', [376, 5, 1142, 1212]), g('red_oak', [720, 785, 1423, 1905]),
                            g('red_oak', [8, 13, 422, 705])],
                    spec=dict(dark_veins=True, even=0.6, gloss=0.55, under=1.15), recolour='jul'),
    'fra_pen': dict(leaflets=[g('ash', [413, 58, 759, 1187]), g('ash', [1191, 194, 1449, 959]),
                              g('ash', [21, 1, 390, 1214])],
                    spec=dict(gloss=0.5, under=1.22), proxy='Fraxinus excelsior leaflets (green ash has 7)'),
    # ---- Orchard relics.
    'pru_dom': dict(leaves=[g('bird_cherry', [723, 240, 1256, 1375]), g('bird_cherry', [79, 169, 639, 1349]),
                            g('bird_cherry', [1570, 310, 1936, 1205])],
                    spec=dict(gloss=0.35, under=1.2), proxy='Prunus padus (bird cherry)'),
    'jug_reg': dict(leaflets=[g('walnut', [1620, 991, 2046, 2039]), g('walnut', [96, 968, 468, 1736]),
                              g('walnut', [1578, 12, 1922, 725])],
                    spec=dict(gloss=0.55, under=1.15)),
}

# The scans (WORK/textures/leaf/downloads/<dir>, each with its licence) for the species without a Grove twig of
# their own; merged into SPECIES when their downloads are there (leaf_layers.py names any species left without one).
# A herbarium sheet's paper, yellowed or not: the object is what is much darker than the sheet.
HERB = dict(thr=0.6, sat=1.0, dark=0.62)
# The Moscow herbarium's fresh scans and a scan on black: the ground is plain, the object differs by colour.
DRIED = 'dried herbarium leaf: luminance and relief only, the colour the species\' July colour'

# The horse chestnut scan: a dark leaf on a ground patched with lighter rectangles.
CHESTNUT = dict(open=5, thr=0.9, sat=1.0, dark=0.5, fill=True)

# Species with no twig of their own in The Grove: scans and photographs (Wikimedia Commons; see sources.json).
# Coordinates are the scan's pixels; 'up' is the base-to-tip direction (degrees clockwise from up the picture);
# 'rel' the blade's length against the species' mean; a crop or a wedge isolates one leaflet of a compound leaf.
SCANS = {
    'car_bet': dict(leaves=[scan('car_bet_6', [257, 273, 726, 1110], up=0.0, rel=1.05, tape=0.7, **HERB),
                            scan('car_bet_8', [348, 377, 712, 1101], up=0.0, rel=0.9, tape=0.7, **HERB),
                            scan('car_bet_8', [895, 352, 1259, 1058], up=0.0, rel=0.88, tape=0.7, note='spotted',
                                 **HERB),
                            scan('car_bet_6', [1023, 259, 1565, 1216], up=0.0, rel=1.2, tape=0.7, note='damaged',
                                 **HERB)],
                    spec=dict(gloss=0.4, under=1.2), recolour='jul', note=DRIED),
    'pop_nig': dict(leaves=[scan('pop_nig_4', [240, 321, 1305, 1870], up=0.0, rel=1.15, paper=False),
                            scan('pop_nig_10', [109, 565, 855, 1402], up=0.0, rel=1.0, petiole='add', **HERB),
                            scan('pop_nig_10', [1101, 584, 1621, 1357], up=0.0, rel=0.8, petiole='add', **HERB),
                            scan('pop_nig_14', [559, 731, 1322, 1570], up=0.0, rel=0.95, petiole='add', fill=True,
                                 note='damaged', thr=0.6, sat=1.0, dark=0.72)],
                    spec=dict(gloss=0.6, under=1.15), recolour='jul', note=DRIED),
    'pop_can': dict(leaves=[scan('pop_can_17', [78, 8, 2105, 1704], up=0.0, rel=1.05, fill=True, spec=dict(even=0.8)),
                            scan('pop_nig_4', [240, 321, 1305, 1870], up=0.0, rel=0.9, paper=False,
                                 note='a black poplar leaf, the hybrid\'s parent')],
                    spec=dict(gloss=0.6, under=1.2), recolour='jul',
                    note='one photograph of its own (shaded in places); the second layer is black poplar'),
    'sal_alb': dict(leaves=[scan('sal_alb_20', [46, 89, 987, 4042], up=0.0, rel=1.2),
                            scan('sal_alb_27', [17, 50, 715, 2789], up=0.0, rel=0.85),
                            scan('sal_alb_34', [30, 56, 882, 3002], up=0.0, rel=0.92)],
                    spec=dict(gloss=0.35, under=1.6)),
    'sal_fra': dict(leaves=[scan('sal_fra_3', [0, 104, 2364, 831], up=90.0, rel=1.02, crop=[0, 0, 2431, 1600],
                                 thr=9.0, sat=1.0, dark=0.0, gb=0.07, fill=True),
                            scan('sal_fra_3', [0, 918, 2334, 1600], up=90.0, rel=0.95, crop=[0, 0, 2431, 1600],
                                 thr=9.0, sat=1.0, dark=0.0, gb=0.07, fill=True)],
                    spec=dict(gloss=0.8, under=1.3, even=0.6),
                    note='a photograph: its highlights are compressed in the luminance, not gone'),
    'mal_dom': dict(leaves=[scan('mal_dom_8', [1088, 26, 2012, 1886], up=351.0, rel=1.05),
                            scan('mal_dom_8', [720, 1125, 2013, 2097], up=321.0, rel=0.95),
                            scan('mal_dom_8', [200, 1440, 1100, 2040], up=300.0, rel=0.75, clip=[200, 1440, 1100, 2040]),
                            scan('mal_dom_8', [100, 30, 1141, 1440], up=25.0, rel=1.15, clip=[100, 30, 1141, 1440])],
                    spec=dict(gloss=0.4, under=1.35, even=0.5), recolour='jul', note=DRIED),
    'pyr_com': dict(leaves=[scan('pyr_com_7', [290, 316, 869, 1741], up=0.0, rel=1.0, **HERB),
                            scan('pyr_com_7', [1004, 207, 1629, 1727], up=8.0, rel=1.15, **HERB),
                            scan('pyr_com_10', [528, 344, 1219, 1521], up=0.0, rel=0.95, note='spotted', **HERB)],
                    spec=dict(gloss=0.55, under=1.25, even=0.4), recolour='jul', note=DRIED),
    'sor_auc': dict(leaflets=[scan('sor_auc_3', up=287.0, rel=1.0, crop=[650, 3780, 1600, 4280], isolate=4),
                              scan('sor_auc_3', up=108.0, rel=0.95, crop=[1720, 4060, 2700, 4560], isolate=4),
                              scan('sor_auc_11', up=78.0, rel=1.15, crop=[1830, 4300, 3400, 5000], isolate=4),
                              scan('sor_auc_11', up=238.0, rel=0.75, crop=[980, 5320, 1740, 6000], isolate=4)],
                    spec=dict(gloss=0.45, under=1.3)),
    'rob_pse': dict(leaflets=[scan('rob_pse_6', up=0.0, crop=[1060, 520, 1400, 1235]),
                              scan('rob_pse_6', up=0.0, crop=[690, 700, 1000, 1240]),
                              scan('rob_pse_6', up=180.0, crop=[530, 1370, 790, 1770])],
                    spec=dict(gloss=0.4, under=1.25)),
    'ace_neg': dict(leaflets=[scan('ace_neg_36', up=0.0, wedge=[1836, 3006, 322, 20, 80], open=3),
                              scan('ace_neg_34', up=0.0, wedge=[1473, 3019, 336, 27, 80], open=3),
                              scan('ace_neg_36', up=52.0, wedge=[1836, 3006, 20, 140, 80], open=3)],
                    spec=dict(gloss=0.5, under=1.25)),
    'aes_hip': dict(leaflets=[scan('aes_hip_0', up=8.0, wedge=[1240, 2010, 345, 30, 60, 520, 13], **CHESTNUT),
                              scan('aes_hip_0', up=52.0, wedge=[1240, 2010, 30, 78, 60, 520, 13], **CHESTNUT)],
                    spec=dict(gloss=0.5, under=1.2),
                    note='two leaflets of one scan; the file\'s ground has smeared rows beside the others'),
}

LATIN = {sid: t['latin'] for sid, t in TB.TREES.items()}
LATIN.setdefault('t_pru_cer', 'Prunus cerasus')
SHARED = dict(TB.SHARED)
ORDER = list(TB.ORDER)


def botany(sid):
    """The species' arch (tree_leaf_botany.py) with its compound or palmate layout (COMPOUND, PALMATE)."""
    a = dict(TB.TREES[sid]['arch'])
    a['draw'] = dict(TB.TREES[sid].get('draw', {}))
    if sid in TB.PALMATE:
        a['palmate'] = dict(TB.PALMATE[sid])
    elif sid in TB.COMPOUND:
        a['compound'] = dict(TB.COMPOUND[sid])
    return a


def species():
    out = dict(SPECIES)
    out.update(SCANS)
    return out
