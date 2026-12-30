# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The trees' leaves and needles (docs/dead-air/TREES_TEXTURES.md; the layers are photographed, made by
tools/trees/textures/leaf_layers.py): per tree
species its leaf kind, the sizes (m) the layers are drawn at and the element sizes their squares are fitted to (the
same keys the shrubs' species carry in tools/shrubs/make_shrubs.py, so tools/trees/make_trees.py can take them as
they are).

Ids are tree_colours.json's (the trees' research); one colliding with a shrub id takes a 't_' prefix (t_pru_cer, the
sour cherry grown as a tree: it wears the shrub's own leaf layers - one species, one leaf).

arch keys: leaf_kind simple | lobed | compound | palmate | needles; leaf_len, leaf_wid [min, max] (a simple leaf's
blade, a compound leaf's leaflet); petiole; compound: leaflets, rachis, leaflet_angle (deg); needles: needle_len,
leaf_spacing (the tuft's stretch of shoot).
"""


def cm(a, b=None):
    return [round(a / 100.0, 4), round((b if b is not None else a) / 100.0, 4)]


def sp(latin, kind, leaf_len, leaf_wid, petiole, **kw):
    return dict(latin=latin, arch=dict(leaf_kind=kind, leaf_len=leaf_len, leaf_wid=leaf_wid, petiole=petiole, **kw))


TREES = {
    # ---- Conifers: needle tufts (a stretch of shoot in its needles).
    'pin_syl': sp('Pinus sylvestris', 'needles', cm(4, 7), cm(0.15, 0.18), 0.0, needle_len=0.052, leaf_spacing=0.1),
    'pic_abi': sp('Picea abies', 'needles', cm(1.5, 2.5), cm(0.1, 0.12), 0.0, needle_len=0.02, leaf_spacing=0.07),
    # ---- Native forest trees.
    'bet_pen': sp('Betula pendula', 'simple', cm(4, 6.5), cm(3, 4.5), 0.022),
    'bet_pub': sp('Betula pubescens', 'simple', cm(3.5, 5.5), cm(2.8, 4.2), 0.015),
    'pop_tre': sp('Populus tremula', 'simple', cm(3.5, 6.5), cm(3.5, 6.5), 0.045),
    'que_rob': sp('Quercus robur', 'lobed', cm(7, 12), cm(4, 7), 0.005),
    'car_bet': sp('Carpinus betulus', 'simple', cm(5.5, 9.5), cm(3, 5), 0.01),
    'ace_pla': sp('Acer platanoides', 'lobed', cm(8, 13), cm(10, 16), 0.08),
    'til_cor': sp('Tilia cordata', 'simple', cm(4, 7), cm(3.5, 6.5), 0.03),
    'fra_exc': sp('Fraxinus excelsior', 'compound', cm(5, 10), cm(1.5, 3), 0.05, leaflets=11, rachis=0.18,
                  leaflet_angle=60),
    'ulm_lae': sp('Ulmus laevis', 'simple', cm(6, 11), cm(3.5, 6), 0.005),
    'ulm_min': sp('Ulmus minor', 'simple', cm(4, 8), cm(2.2, 4.5), 0.006),
    'sor_auc': sp('Sorbus aucuparia', 'compound', cm(3, 5.5), cm(1, 1.8), 0.03, leaflets=13, rachis=0.12,
                  leaflet_angle=70),
    # ---- Floodplain and wetland trees.
    'aln_glu': sp('Alnus glutinosa', 'simple', cm(4, 9), cm(3.5, 7.5), 0.015),
    'sal_alb': sp('Salix alba', 'simple', cm(6, 10), cm(1, 1.8), 0.006),
    'sal_fra': sp('Salix x fragilis', 'simple', cm(9, 15), cm(1.5, 3), 0.01),
    'pop_nig': sp('Populus nigra', 'simple', cm(5, 9), cm(4.5, 8.5), 0.04),
    'pop_alb': sp('Populus alba', 'lobed', cm(5, 10), cm(4.5, 9), 0.035),
    'pop_can': sp('Populus x canadensis', 'simple', cm(7, 10), cm(6.5, 9.5), 0.05),
    # ---- Village, roadside and planted trees.
    'rob_pse': sp('Robinia pseudoacacia', 'compound', cm(2.5, 4.5), cm(1.4, 2.5), 0.03, leaflets=15, rachis=0.17,
                  leaflet_angle=75),
    'ace_neg': sp('Acer negundo', 'compound', cm(5.5, 10), cm(3, 6), 0.06, leaflets=5, rachis=0.08, leaflet_angle=55),
    'ace_pse': sp('Acer pseudoplatanus', 'lobed', cm(8, 13), cm(9, 15), 0.07),
    'aes_hip': sp('Aesculus hippocastanum', 'palmate', cm(10, 20), cm(3.5, 7), 0.12, leaflets=7, leaflet_angle=84),
    'que_rub': sp('Quercus rubra', 'lobed', cm(12, 20), cm(8, 13), 0.035),
    'fra_pen': sp('Fraxinus pennsylvanica', 'compound', cm(6, 11), cm(2, 4), 0.045, leaflets=7, rachis=0.13,
                  leaflet_angle=55),
    # ---- Orchard relics.
    'mal_dom': sp('Malus domestica', 'simple', cm(4.5, 9), cm(3, 5.5), 0.02),
    'pyr_com': sp('Pyrus communis', 'simple', cm(3.5, 7.5), cm(2.5, 5), 0.03),
    'pru_dom': sp('Prunus domestica', 'simple', cm(4.5, 9.5), cm(2.5, 5), 0.015),
    'jug_reg': sp('Juglans regia', 'compound', cm(7, 14), cm(3.5, 6.5), 0.06, leaflets=7, rachis=0.18, leaflet_angle=65),
}

# Tree species wearing a shrub species' leaf layers (the same species grown as a tree).
SHARED = {'t_pru_cer': 'pru_cer'}

# Compound leaves: leaflets of the layers, the size of the pairs from the base up, the terminal's, the leaflets'
# stalk (shares of the leaflet's length); whole: the trees carry the whole leaf (its layers <sid>_a, _b) as one leaf,
# not its leaflets one by one.
COMPOUND = {
    'fra_exc': dict(n=(11, 9), whole=True, sizes=(0.72, 1.0), term=1.0, stalk=0.0, tstalk=0.08),
    'fra_pen': dict(n=(7, 9), whole=True, sizes=(0.8, 1.0), term=1.05, stalk=0.04, tstalk=0.1),
    'sor_auc': dict(n=(13, 15), whole=True, sizes=(0.85, 1.0), term=0.9, stalk=0.0, tstalk=0.06),
    'rob_pse': dict(n=(15, 13), whole=True, sizes=(0.85, 1.0), term=0.95, stalk=0.08, tstalk=0.1),
    'ace_neg': dict(n=(5, 3), sizes=(0.85, 1.0), term=1.15, stalk=0.08, tstalk=0.18, lobed_lateral=(False, True)),
    'jug_reg': dict(n=(7, 9), sizes=(0.62, 1.0), term=1.15, stalk=0.0, tstalk=0.12),
}
# Palmately compound leaves: leaflets fanning from the petiole's tip (the middle largest), their spread.
PALMATE = {'aes_hip': dict(n=(7, 5), spread=88.0, sizes=(1.0, 0.85, 0.66, 0.46))}

# Every tree species of the research, in its order (tree_colours.json), the shared ones included.
ORDER = ['pin_syl', 'pic_abi', 'bet_pen', 'bet_pub', 'pop_tre', 'que_rob', 'car_bet', 'ace_pla', 'til_cor', 'fra_exc',
         'ulm_lae', 'ulm_min', 'sor_auc', 'aln_glu', 'sal_alb', 'sal_fra', 'pop_nig', 'pop_alb', 'pop_can', 'rob_pse',
         'ace_neg', 'ace_pse', 'aes_hip', 'que_rub', 'fra_pen', 'mal_dom', 'pyr_com', 't_pru_cer', 'pru_dom', 'jug_reg']
