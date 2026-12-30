"""The paired kills with a knife, motion by motion. tools/animation/knife_kills.py makes the table and the clips of them.

`left` and `right` are what the hands do at their moments: On a place of the man, the Blade in him, Held or at Rest before the
eye. Directions are those of the pair: to the right, up and ahead of the one with the knife. `man` is what the body of the man
does, told from where he stands and looks; a key says only what changes. The names of the places are in CONTACTS.
"""
from knife_kills import TIP, Blade, Held, On, Rest, stab


class Move:
    def __init__(self, name, what, side, states, distance, seconds, takes, enters, lets_go, wounds, left, right, man,
                 eye=(), look=(20, 16), looks="throat", reverse=False):
        self.name, self.what, self.side = f"knife_{name}", what, side
        self.states = states.split()
        self.alert, self.low = "alert" in self.states, "low" in self.states
        self.distance, self.seconds, self.takes = distance, seconds, takes
        self.enters, self.lets_go, self.wounds = enters, lets_go, wounds
        self.left, self.right, self.man = left, right, man
        self.eye, self.look, self.looks = list(eye), look, looks
        self.reverse = reverse


def kneels(way=0.06, height=0.50, **more):
    """On his knees."""
    return dict(hips=(0, height, way), feet=((-0.14, 0.10, way - 0.40), (0.14, 0.10, way - 0.40)), feet_turn=(62, 62), **more)


def sags(height=0.74, way=0.0, **more):
    return dict(hips=(0, height, way), **more)


# The left hand on him, from each side.
MOUTH_BEHIND = On("mouth", (1.0, 0.12, -0.05), 0.55)
THROAT_BEHIND = On("throat", (1.0, 0.10, -0.10), 0.7)
MOUTH_FRONT = On("mouth", (0.35, 0.93, 0.0), 0.5)
MOUTH_LEFT = On("mouth", (0.0, 0.35, 0.93), 0.55)
CHIN_FRONT = On("chin", (0.2, 0.95, 0.2), 0.45)
FOREHEAD_BEHIND = On("forehead", (0.95, 0.3, 0.0), 0.7)
SHOULDER_BEHIND = On("shoulder_l", (0.25, 0.0, 0.97), 0.95)
SHOULDER_FRONT = On("shoulder_r", (0.1, 0.25, 0.97), 0.95)
HIND_RIGHT = On("hind", (0.25, 0.75, 0.6), 0.7)
NAPE_RIGHT = On("nape", (0.35, 0.35, 0.87), 1.0)
CHEST_LEFT = On("chest", (0.0, 0.25, 0.97), 0.7)
CHEST_TURNED = On("collar_r", (0.75, 0.6, 0.3), 0.8, off=(0, -0.06, 0), palm=(0.1, -0.1, 1.0))
OPENS = Rest((-0.26, -0.20, 0.42), (-0.05, 0.55, 0.83), (0.35, -0.55, 0.75), 0.5)
FALLS = Rest((-0.27, -0.42, 0.30), (-0.1, 0.4, 0.9), (0.2, -0.9, 0.3), 0.7)


def slash(first, last, start, end, way, edge, ref=None):
    """The blade is drawn along him: from near the guard to the tip."""
    ref = start if ref is None else ref
    return [(start, Blade(first, way, 0.150, ref, edge)), (end, Blade(last, way, TIP - 0.012, ref, edge), "hit")]


def twice(wind, first, second, holds, leaves, contact, way, depth=0.12, draw=0.05, off=(0, 0, 0)):
    """In, half out and in again."""
    at = lambda far: Blade(contact, way, far, first, off=off)
    between = (first + second) / 2
    return [(wind, at(TIP + 0.22)), (first, at(TIP - depth), "hit"), (between, at(TIP + draw), "out"),
            (second, at(TIP - depth - 0.02), "hit"), (holds, at(TIP - depth - 0.02)), (leaves, at(TIP + 0.17), "out")]


MOVES = [
    # ---- from behind, he knows nothing
    Move("behind_throat", "The hand over the mouth, the head back, the blade across the throat.", "behind", "calm",
         0.56, 2.45, 0.30, [0.86], 1.95, ["throat"],
         left=[(0.30, MOUTH_BEHIND, "out"), (1.55, MOUTH_BEHIND), (1.95, SHOULDER_BEHIND), (2.12, OPENS)],
         right=[(0.40, Held((0.33, -0.06, 0.44), (-0.75, 0.25, 0.6))),
                (0.62, Blade("throat_l", (-0.93, 0.10, 0.28), 0.150, 0.80, (0, 0, -1), off=(0.05, 0.0, 0.10)))]
         + slash("throat_l", "throat_r", 0.80, 1.04, (-0.93, 0.10, 0.28), (0, 0, -1))
         + [(1.24, Held((0.40, -0.16, 0.38), (-0.6, 0.35, 0.7)), "out"), (2.0, Held((0.36, -0.34, 0.32), (-0.4, 0.5, 0.75)))],
         man=[(0.20, {}), (0.36, dict(hips=(0, 0.93, -0.06), turn=-7, curl=-10, nod=-20, hands=("arm", "arm"))),
              (0.78, dict(hips=(0, 0.92, -0.07), nod=-30)), (1.06, dict(nod=-36, hands=("arm", "throat"))),
              (1.32, dict(hips=(0, 0.84, -0.03), curl=0, nod=-14, hands=("throat", "throat"))),
              (1.95, kneels(0.02, 0.52, turn=2, curl=14, nod=10))]),
    Move("behind_neck", "The hand over the mouth, the blade from above into the side of the neck.", "behind", "calm",
         0.55, 2.2, 0.28, [0.70], 1.72, ["neck_r"], reverse=True,
         left=[(0.28, MOUTH_BEHIND, "out"), (1.45, MOUTH_BEHIND), (1.80, On("shoulder_l", (0.3, 0.1, 0.95), 0.8)), (1.96, OPENS)],
         right=[(0.44, Held((0.30, 0.16, 0.36), (-0.35, -0.5, 0.8)))]
         + stab(0.54, 0.70, 1.26, 1.44, "neck_r", (-0.72, -0.62, 0.30), 0.12, 0.20),
         man=[(0.18, {}), (0.34, dict(hips=(0, 0.93, -0.05), turn=-6, curl=-8, nod=-16, tilt=-14, hands=("arm", "arm"))),
              (0.68, dict(tilt=-18)), (0.78, dict(lean=-8, nod=-10, tilt=-8, curl=-2, hands=("arm", "knife"))),
              (1.20, dict(hips=(0, 0.80, -0.04), nod=-6)),
              (1.72, kneels(0.03, 0.52, turn=2, curl=16, nod=16, tilt=12, lean=4, hands=("hang", "hang")))]),
    Move("behind_kidney", "The hand on the throat, the blade under the ribs of the back, twice.", "behind", "calm",
         0.46, 2.3, 0.30, [0.60, 0.94], 1.80, ["kidney_r", "kidney_r"], looks="throat",
         left=[(0.30, THROAT_BEHIND, "out"), (1.55, THROAT_BEHIND), (1.88, SHOULDER_BEHIND), (2.04, OPENS)],
         right=twice(0.42, 0.60, 0.94, 1.30, 1.50, "kidney_r", (-0.28, 0.30, 0.91), 0.13),
         man=[(0.18, {}), (0.36, dict(hips=(0, 0.94, -0.04), turn=-5, curl=-6, nod=-14, hands=("arm", "arm"))),
              (0.58, {}), (0.70, dict(hips=(0, 0.94, -0.03), turn=-9, curl=-6, nod=-14, lean=3, hands=("arm", (0.40, -0.20, -0.20)))),
              (0.92, dict(curl=-8, nod=-14)), (1.04, dict(hips=(0, 0.93, -0.03), turn=-9, curl=-7, nod=-14, lean=3)),
              (1.36, dict(hips=(0, 0.90, -0.02), turn=-9, curl=-4, nod=-12, hands=("arm", "hang"))),
              (1.80, kneels(0.08, 0.52, turn=6, curl=14, nod=12, lean=4, hands=("hang", "hang")))]),
    Move("behind_skull", "The head is pulled back, the blade goes up under the skull.", "behind", "calm",
         0.56, 1.95, 0.30, [0.66], 1.46, ["skull"], looks="nape",
         left=[(0.30, FOREHEAD_BEHIND, "out"), (1.16, FOREHEAD_BEHIND), (1.50, On("shoulder_l", (0.3, 0.1, 0.95), 0.7)), (1.66, OPENS)],
         right=[(0.40, Held((0.24, -0.26, 0.28), (-0.2, 0.75, 0.6)))]
         + stab(0.50, 0.66, 1.02, 1.20, "skull", (-0.16, 0.80, 0.58), 0.11, 0.18),
         man=[(0.20, {}), (0.36, dict(hips=(0, 0.93, -0.05), turn=-6, curl=-8, nod=-24, hands=((-0.24, 0.06, 0.24), (0.24, 0.0, 0.26)))),
              (0.64, dict(nod=-28)), (0.74, dict(hips=(0, 0.95, 0.0), nod=-10, curl=-14, hands=((-0.34, -0.10, 0.12), (0.36, -0.12, 0.10)))),
              (1.04, dict(hips=(0, 0.82, 0.0), curl=0, nod=4, hands=("hang", "hang"))),
              (1.46, kneels(0.06, 0.54, turn=6, curl=20, nod=26))]),

    # ---- from behind, he is ready to fight
    Move("behind_back", "Pulled back by the shoulder on to the blade.", "behind", "alert",
         0.62, 1.75, 0.24, [0.56], 1.22, ["back_r"], looks="nape",
         left=[(0.24, SHOULDER_BEHIND, "out"), (1.08, SHOULDER_BEHIND), (1.30, OPENS)],
         right=stab(0.38, 0.56, 0.98, 1.16, "back_r", (-0.30, 0.22, 0.92), 0.13, 0.24),
         man=[(0.16, {}), (0.32, dict(hips=(0, 0.90, -0.08), turn=-6, curl=-6, twist=-16, nod=-10, shake=-14)),
              (0.54, dict(twist=-20)), (0.66, dict(hips=(0, 0.92, 0.04), turn=-8, curl=-28, nod=-30, twist=-10, shake=0,
                                                 hands=((-0.46, -0.06, 0.06), (0.46, -0.10, 0.02)))),
              (0.96, dict(hips=(0, 0.82, 0.02), curl=-16, nod=-16, hands=((-0.40, -0.24, 0.10), (0.38, -0.30, 0.08)))),
              (1.22, sags(0.66, 0.08, turn=6, curl=8, nod=8, feet=((-0.13, 0.12, 0.10), (0.15, 0.12, -0.28)), feet_turn=(0, 40)))]),
    Move("behind_collar", "The blade from above behind the collarbone.", "behind", "alert",
         0.56, 1.8, 0.26, [0.58], 1.32, ["collar_r"], reverse=True,
         left=[(0.26, SHOULDER_BEHIND, "out"), (1.18, SHOULDER_BEHIND), (1.40, OPENS)],
         right=[(0.36, Held((0.28, 0.20, 0.32), (-0.25, -0.45, 0.85)))]
         + stab(0.44, 0.58, 1.02, 1.20, "collar_r", (-0.18, -0.96, 0.20), 0.14, 0.18),
         man=[(0.18, {}), (0.34, dict(hips=(0, 0.90, -0.05), turn=0, curl=-4, twist=0, nod=-10, shake=12)),
              (0.56, {}), (0.66, dict(hips=(0, 0.82, -0.02), curl=8, lean=12, nod=-4, tilt=14, hands=("gun", "knife"))),
              (1.00, dict(hips=(0, 0.74, 0.0), lean=14, curl=10, hands=((-0.30, -0.32, 0.20), "knife"))),
              (1.32, kneels(0.06, 0.54, turn=8, curl=22, lean=10, nod=18, tilt=8, hands=("hang", "hang")))]),
    Move("behind_ribs", "The hand on the throat, the blade between the ribs, twice.", "behind", "alert",
         0.52, 1.95, 0.28, [0.58, 0.88], 1.46, ["ribs_r", "ribs_r"], looks="throat",
         left=[(0.28, THROAT_BEHIND, "out"), (1.26, THROAT_BEHIND), (1.54, SHOULDER_BEHIND), (1.70, OPENS)],
         right=twice(0.42, 0.58, 0.88, 1.10, 1.28, "ribs_r", (-0.94, 0.20, 0.22), 0.12, 0.05, off=(0.0, -0.02, -0.02)),
         man=[(0.18, {}), (0.36, dict(hips=(0, 0.92, -0.06), turn=-5, curl=-6, nod=-12, twist=0, hands=("arm", "gun"))),
              (0.56, {}), (0.68, dict(lean=16, curl=2, nod=-12, tilt=-6, hands=("arm", (0.26, -0.26, 0.16)))),
              (0.86, dict(lean=8)), (0.98, dict(hips=(0, 0.88, -0.04), lean=20, nod=-10, hands=("arm", "ribs_r"))),
              (1.20, dict(hips=(0, 0.76, 0.0), lean=14)),
              (1.46, kneels(0.05, 0.54, turn=4, curl=14, lean=12, nod=18, hands=("hang", "ribs_r")))]),
    Move("behind_nape", "One blow into the nape, and he is pushed away.", "behind", "alert",
         0.66, 1.4, 0.26, [0.40], 0.92, ["nape"], reverse=True, looks="nape",
         left=[(0.26, On("back_l", (0.1, 0.55, 0.83), 0.5), "out"), (0.62, On("back_l", (0.1, 0.55, 0.83), 0.5)),
               (0.86, Rest((-0.16, -0.16, 0.56), (0.05, 0.8, 0.6), (0.1, -0.5, 0.85), 0.3), "out"), (1.06, FALLS)],
         right=[(0.18, Held((0.30, 0.20, 0.28), (-0.3, -0.3, 0.9)))]
         + stab(0.27, 0.40, 0.62, 0.76, "nape", (-0.26, -0.60, 0.76), 0.12, 0.18),
         man=[(0.34, {}), (0.48, dict(hips=(0, 0.88, 0.05), turn=8, curl=16, nod=14, hands=((-0.34, -0.12, 0.26), (0.32, -0.20, 0.20)))),
              (0.64, dict(hips=(0, 0.82, 0.08), curl=10, nod=-6)),
              (0.92, sags(0.66, 0.20, turn=22, curl=18, nod=20, feet=((-0.13, 0.12, 0.24), (0.15, 0.13, -0.24)), feet_turn=(0, 48),
                          hands=("hang", "hang")))]),

    # ---- from the front, he does not expect it
    Move("front_heart", "Taken by the shoulder and pulled on to the blade, under the ribs and up.", "front", "calm",
         0.66, 2.3, 0.26, [0.52], 1.72, ["solar"], looks="throat",
         left=[(0.26, SHOULDER_FRONT, "out"), (1.50, SHOULDER_FRONT), (1.84, On("shoulder_r", (0.1, 0.35, 0.93), 0.6)), (2.0, OPENS)],
         right=stab(0.34, 0.52, 1.30, 1.52, "solar", (-0.14, 0.58, 0.80), 0.14, 0.22),
         man=[(0.16, {}), (0.32, dict(hips=(0, 0.94, 0.02), curl=4, nod=-6, twist=-10, hands=((-0.30, -0.20, 0.22), (0.26, -0.20, 0.26)))),
              (0.50, {}), (0.62, dict(hips=(0, 0.93, -0.05), turn=10, curl=26, twist=0, nod=-22, hands=("knife", "knife"))),
              (1.05, dict(hips=(0, 0.86, -0.02), curl=28, nod=4)),
              (1.72, kneels(0.06, 0.54, turn=10, curl=26, nod=26, hands=("belly", "belly")))]),
    Move("front_chin", "The palm over the face, the blade under the chin.", "front", "calm",
         0.62, 1.95, 0.24, [0.56], 1.42, ["throat"], looks="throat",
         left=[(0.24, MOUTH_FRONT, "out"), (1.10, MOUTH_FRONT), (1.46, On("shoulder_r", (0.1, 0.4, 0.9), 0.6)), (1.62, OPENS)],
         right=stab(0.40, 0.56, 0.98, 1.16, "throat", (-0.22, 0.72, 0.66), 0.10, 0.20, off=(0, 0.03, 0)),
         man=[(0.14, {}), (0.30, dict(hips=(0, 0.94, -0.05), turn=-6, curl=-8, nod=-22, hands=((-0.30, 0.0, 0.24), (0.28, 0.0, 0.26)))),
              (0.54, dict(nod=-26)), (0.66, dict(hips=(0, 0.95, -0.06), nod=-34, curl=-12, hands=("knife", "knife"))),
              (0.98, dict(hips=(0, 0.84, -0.04), nod=-18, curl=0)),
              (1.42, kneels(0.0, 0.54, turn=0, curl=12, nod=10, hands=("throat", "throat")))]),
    Move("front_belly", "Two thrusts into the belly, and he is laid down by the shoulder.", "front", "calm",
         0.68, 2.05, 0.28, [0.36, 0.68], 1.52, ["belly", "solar"], looks="chest",
         left=[(0.30, SHOULDER_FRONT, "out"), (1.30, SHOULDER_FRONT), (1.62, On("shoulder_r", (0.1, 0.5, 0.85), 0.5)), (1.78, OPENS)],
         right=[(0.18, Blade("belly", (-0.18, 0.34, 0.92), TIP + 0.24, 0.36)), (0.36, Blade("belly", (-0.18, 0.34, 0.92), TIP - 0.13, 0.36), "hit"),
                (0.52, Blade("belly", (-0.18, 0.34, 0.92), TIP + 0.08, 0.36), "out"),
                (0.68, Blade("solar", (-0.12, 0.52, 0.84), TIP - 0.14, 0.68), "hit"),
                (1.12, Blade("solar", (-0.12, 0.52, 0.84), TIP - 0.14, 0.68)), (1.32, Blade("solar", (-0.12, 0.52, 0.84), TIP + 0.16, 0.68), "out")],
         man=[(0.32, {}), (0.44, dict(hips=(0, 0.92, -0.10), turn=12, curl=20, nod=-16, hands=((-0.22, -0.30, 0.22), (0.20, -0.32, 0.22)))),
              (0.66, dict(curl=16)), (0.78, dict(hips=(0, 0.90, -0.12), turn=14, curl=30, nod=-10, hands=("arm", "knife"))),
              (1.12, dict(hips=(0, 0.78, -0.06), curl=32, nod=10)),
              (1.52, kneels(0.04, 0.52, turn=14, curl=32, nod=26, hands=("belly", "belly")))]),
    Move("front_hook", "Held by the back of the head, the blade hooked into the side of the neck.", "front", "calm",
         0.62, 1.95, 0.28, [0.54], 1.42, ["neck_l"], reverse=True, looks="throat",
         left=[(0.28, On("neck_r", (0.25, 0.35, 0.9), 0.9, off=(0, 0.03, 0)), "out"), (1.14, On("neck_r", (0.25, 0.35, 0.9), 0.9, off=(0, 0.03, 0))),
               (1.46, On("shoulder_r", (0.1, 0.4, 0.9), 0.6)), (1.62, OPENS)],
         right=[(0.32, Held((0.38, 0.06, 0.34), (-0.6, -0.35, 0.7)))]
         + stab(0.40, 0.54, 0.96, 1.14, "neck_l", (-0.86, -0.42, 0.28), 0.11, 0.18),
         man=[(0.16, {}), (0.34, dict(hips=(0, 0.93, 0.02), curl=6, nod=2, tilt=6, hands=((-0.26, -0.10, 0.28), (0.26, -0.10, 0.26)))),
              (0.52, {}), (0.62, dict(hips=(0, 0.90, 0.0), lean=8, tilt=12, nod=-8, hands=("knife", "arm"))),
              (1.00, dict(hips=(0, 0.78, 0.02), curl=12, tilt=6)),
              (1.42, kneels(0.06, 0.53, turn=6, curl=20, tilt=-8, nod=18, hands=("neck_l", "hang")))]),

    # ---- from the front, against his weapon
    Move("front_gun_aside", "The barrel is knocked aside, the blade goes into the side of the neck.", "front", "alert",
         0.68, 1.75, 0.20, [0.52], 1.22, ["neck_l"], looks="throat",
         left=[(0.06, Rest((-0.05, -0.32, 0.30), (0.1, 0.6, 0.8), (-0.5, -0.3, 0.8), 0.5)),
               (0.20, On("chest", (0.1, 0.6, 0.8), 0.5, off=(0.12, -0.12, -0.24), palm=(-0.8, -0.3, 0.5)), "out"),
               (0.44, On("side_r", (0.0, 0.5, 0.87), 0.7, off=(-0.02, -0.02, -0.06)), "out"),
               (1.06, On("side_r", (0.0, 0.5, 0.87), 0.7, off=(-0.02, -0.02, -0.06))), (1.30, OPENS)],
         right=[(0.30, Held((0.36, -0.16, 0.30), (-0.45, 0.35, 0.8)))]
         + stab(0.37, 0.52, 0.90, 1.08, "neck_l", (-0.80, 0.18, 0.56), 0.12, 0.20),
         man=[(0.12, {}), (0.26, dict(hips=(0, 0.90, -0.03), twist=36, curl=4, hands=((0.16, -0.30, 0.42), (0.30, -0.36, 0.12)))),
              (0.50, dict(nod=-8)), (0.60, dict(hips=(0, 0.88, -0.05), twist=20, lean=10, tilt=14, nod=-10, hands=("knife", (0.34, -0.36, 0.10)))),
              (0.92, dict(hips=(0, 0.78, -0.02), twist=8, curl=10)),
              (1.22, sags(0.62, 0.02, turn=6, curl=16, tilt=4, nod=14, feet=((-0.13, 0.12, 0.12), (0.15, 0.12, -0.34)), feet_turn=(0, 48),
                          hands=("neck_l", "hang")))]),
    Move("front_gun_down", "The weapon is pressed down, the blade falls behind the collarbone.", "front", "alert",
         0.66, 1.75, 0.22, [0.54], 1.24, ["collar_l"], reverse=True, looks="chest",
         left=[(0.22, On("chest", (0.35, 0.35, 0.87), 0.9, off=(0.0, -0.08, -0.26), palm=(0.0, -0.95, 0.3)), "out"),
               (0.42, On("belly", (0.35, 0.35, 0.87), 0.9, off=(0.0, 0.08, -0.20), palm=(0.0, -0.95, 0.3))),
               (0.96, On("belly", (0.35, 0.35, 0.87), 0.9, off=(0.0, 0.08, -0.16), palm=(0.0, -0.95, 0.3))), (1.22, OPENS)],
         right=[(0.30, Held((0.28, 0.20, 0.34), (-0.2, -0.4, 0.9)))]
         + stab(0.40, 0.54, 0.94, 1.12, "collar_l", (-0.16, -0.94, 0.30), 0.14, 0.18),
         man=[(0.12, {}), (0.30, dict(hips=(0, 0.88, -0.03), curl=16, nod=-14, hands=((-0.04, -0.46, 0.36), (0.14, -0.48, 0.20)))),
              (0.52, {}), (0.62, dict(hips=(0, 0.82, -0.05), lean=-12, curl=14, nod=-12, tilt=-10, hands=((-0.10, -0.44, 0.30), "knife"))),
              (0.94, dict(hips=(0, 0.72, -0.02), curl=18)),
              (1.24, kneels(0.06, 0.54, turn=8, curl=24, lean=-8, nod=20, hands=("hang", "collar_l")))]),
    Move("front_gun_ribs", "The weapon is thrust up, the blade goes in under the arm.", "front", "alert",
         0.64, 1.65, 0.20, [0.46], 1.14, ["ribs_l"], looks="chest",
         left=[(0.20, On("chest", (0.3, 0.75, 0.6), 0.8, off=(0.02, -0.06, -0.26), palm=(-0.2, 0.6, 0.75)), "out"),
               (0.38, On("chest", (0.3, 0.75, 0.6), 0.8, off=(-0.02, 0.16, -0.20), palm=(-0.2, 0.6, 0.75))),
               (0.92, On("chest", (0.3, 0.75, 0.6), 0.8, off=(-0.02, 0.12, -0.16), palm=(-0.2, 0.6, 0.75))), (1.18, OPENS)],
         right=stab(0.30, 0.46, 0.84, 1.02, "ribs_l", (-0.78, 0.24, 0.58), 0.13, 0.22, off=(0, 0, -0.03)),
         man=[(0.12, {}), (0.28, dict(hips=(0, 0.91, -0.03), curl=-4, nod=-14, hands=((0.12, 0.00, 0.28), (0.27, -0.12, 0.10)))),
              (0.44, {}), (0.55, dict(hips=(0, 0.88, -0.02), lean=-20, curl=8, nod=-14, tilt=-6)),
              (0.86, dict(hips=(0, 0.76, 0.0), lean=-16, curl=14, hands=((-0.16, -0.30, 0.22), (0.14, -0.30, 0.24)))),
              (1.14, kneels(0.05, 0.55, turn=6, curl=20, lean=-12, nod=16, hands=("ribs_l", "hang")))]),
    Move("front_push", "The palm under the chin, the blade into the throat, and he falls on his back.", "front", "alert",
         0.62, 1.6, 0.20, [0.46], 1.02, ["throat"], looks="chin",
         left=[(0.20, CHIN_FRONT, "out"), (0.74, CHIN_FRONT), (1.00, Rest((-0.12, -0.10, 0.58), (0.1, 0.85, 0.5), (0.1, -0.35, 0.93), 0.3), "out"),
               (1.22, FALLS)],
         right=stab(0.30, 0.46, 0.72, 0.88, "throat", (-0.30, 0.46, 0.84), 0.11, 0.20),
         man=[(0.12, {}), (0.26, dict(hips=(0, 0.91, -0.05), turn=-8, curl=-10, nod=-26, hands=((-0.32, -0.30, 0.18), (0.34, -0.26, 0.08)))),
              (0.44, dict(nod=-30)), (0.54, dict(hips=(0, 0.92, -0.08), turn=-12, curl=-16, nod=-34, hands=("knife", (0.36, -0.10, 0.10)))),
              (0.76, dict(hips=(0, 0.86, -0.14), turn=-16, feet=((-0.13, 0.12, 0.12), (0.15, 0.12, -0.36)), hands=("throat", (0.42, -0.08, 0.06)))),
              (1.02, dict(hips=(0, 0.74, -0.28), turn=-28, curl=-8, nod=-16, feet=((-0.13, 0.13, 0.10), (0.15, 0.12, -0.44)),
                          hands=("throat", (0.44, -0.02, 0.10))))]),

    # ---- he is taken from his left: the left hand before his face, the blade behind it
    Move("left_neck", "The hand over the mouth, the blade into the near side of the neck.", "left", "calm",
         0.58, 1.95, 0.28, [0.58], 1.46, ["neck_l"], looks="neck_l",
         left=[(0.28, MOUTH_LEFT, "out"), (1.22, MOUTH_LEFT), (1.52, On("chest", (0.0, 0.3, 0.95), 0.6)), (1.68, OPENS)],
         right=stab(0.42, 0.58, 1.02, 1.20, "neck_l", (-0.40, 0.16, 0.90), 0.12, 0.22),
         man=[(0.16, {}), (0.34, dict(hips=(0, 0.94, -0.03), turn=-3, nod=-10, tilt=8, hands=("arm", "arm"))),
              (0.56, {}), (0.66, dict(hips=(0.05, 0.93, -0.03), bank=4, lean=10, tilt=16, nod=-14)),
              (1.02, dict(hips=(0.05, 0.82, -0.02), tilt=6, hands=("knife", "arm"))),
              (1.46, kneels(0.04, 0.53, turn=4, curl=14, tilt=-6, nod=14, lean=4, hands=("neck_l", "hang")))]),
    Move("left_nape", "The hand over the mouth, the blade from above into the nape.", "left", "calm",
         0.58, 1.9, 0.28, [0.58], 1.40, ["nape"], reverse=True, looks="neck_l",
         left=[(0.28, MOUTH_LEFT, "out"), (1.16, MOUTH_LEFT), (1.46, On("chest", (0.0, 0.3, 0.95), 0.6)), (1.62, OPENS)],
         right=[(0.36, Held((0.34, 0.16, 0.36), (-0.4, -0.4, 0.8)))]
         + stab(0.44, 0.58, 0.96, 1.14, "nape", (-0.74, -0.52, 0.42), 0.12, 0.18),
         man=[(0.16, {}), (0.34, dict(hips=(0, 0.94, 0.0), nod=8, curl=4, hands=("arm", "arm"))), (0.56, dict(nod=12)),
              (0.66, dict(hips=(0, 0.93, 0.05), nod=-8, curl=-8, hands=((-0.30, -0.16, 0.22), (0.30, -0.18, 0.20)))),
              (0.98, dict(hips=(0, 0.80, 0.04), curl=4, nod=4, hands=("hang", "hang"))),
              (1.40, kneels(0.08, 0.53, turn=8, curl=20, nod=24))]),
    Move("left_ribs", "The hand on the chest, the blade between the ribs, twice.", "left", "calm",
         0.60, 1.9, 0.28, [0.44, 0.76], 1.42, ["ribs_l", "ribs_l"], looks="neck_l",
         left=[(0.28, CHEST_LEFT, "out"), (1.24, CHEST_LEFT), (1.50, On("chest", (0.0, 0.5, 0.87), 0.5)), (1.64, OPENS)],
         right=twice(0.26, 0.44, 0.76, 1.04, 1.22, "ribs_l", (-0.30, 0.26, 0.92), 0.13),
         man=[(0.16, {}), (0.30, dict(shake=-26, nod=2, hands=((-0.24, -0.14, 0.24), "hang"))), (0.42, {}),
              (0.54, dict(hips=(0.05, 0.93, 0), lean=-14, curl=6, nod=-12, shake=-10, hands=((-0.30, -0.24, 0.20), "arm"))),
              (0.74, dict(lean=-8)), (0.86, dict(hips=(0.06, 0.89, 0), lean=-20, curl=12, nod=-4, hands=("knife", "arm"))),
              (1.10, dict(hips=(0.05, 0.78, 0.0))),
              (1.42, kneels(0.04, 0.53, turn=6, curl=20, lean=-12, nod=18, hands=("ribs_l", "hang")))]),
    Move("left_turned", "Turned by the shoulder to face the blade.", "left", "calm",
         0.66, 2.1, 0.26, [0.66], 1.56, ["heart"], looks="chest",
         left=[(0.26, On("shoulder_l", (0.0, 0.2, 0.98), 0.9), "out"), (0.40, On("shoulder_l", (0.0, 0.2, 0.98), 0.9)),
               (0.56, CHEST_TURNED, "out"), (1.36, CHEST_TURNED), (1.66, CHEST_TURNED), (1.82, OPENS)],
         right=stab(0.50, 0.66, 1.16, 1.36, "heart", (-0.24, 0.30, 0.92), 0.14, 0.22),
         man=[(0.20, {}), (0.36, dict(yaw=-30, twist=-16, shake=-24, feet=((-0.10, 0.14, 0.04), (0.14, 0.14, 0.05)))),
              (0.54, dict(yaw=-66, twist=-10, shake=-6, nod=-6, hips=(0, 0.93, 0.0), feet=((-0.03, 0.12, 0.13), (0.05, 0.12, -0.13)),
                          hands=((-0.30, -0.14, 0.24), (0.28, -0.16, 0.24)))),
              (0.64, {}), (0.76, dict(hips=(0.05, 0.92, 0.0), curl=18, nod=-18, twist=0, shake=0, hands=("arm", "knife"))),
              (1.16, dict(hips=(0.04, 0.80, 0.0), curl=22, nod=6)),
              (1.56, dict(hips=(-0.02, 0.54, 0.0), turn=8, curl=24, nod=24, hands=("heart", "heart"),
                          feet=((0.32, 0.10, 0.02), (0.38, 0.10, -0.24)), feet_turn=(60, 60)))]),

    Move("left_collar", "His arms are pressed to him, the blade falls behind the collarbone.", "left", "alert",
         0.60, 1.7, 0.24, [0.52], 1.20, ["collar_l"], reverse=True, looks="neck_l",
         left=[(0.24, On("chest", (0.0, 0.1, 1.0), 0.8, off=(-0.16, -0.16, 0.0), palm=(0.9, -0.4, 0.1)), "out"),
               (0.94, On("chest", (0.0, 0.1, 1.0), 0.8, off=(-0.12, -0.18, 0.0), palm=(0.9, -0.4, 0.1))), (1.20, OPENS)],
         right=[(0.30, Held((0.28, 0.20, 0.32), (-0.2, -0.4, 0.9)))]
         + stab(0.38, 0.52, 0.90, 1.08, "collar_l", (-0.14, -0.93, 0.34), 0.14, 0.18),
         man=[(0.16, {}), (0.32, dict(twist=0, curl=8, shake=-30, nod=-8, hands=((-0.06, -0.32, 0.34), (0.12, -0.36, 0.20)))), (0.50, {}),
              (0.60, dict(hips=(0.03, 0.82, -0.02), lean=-14, shake=-14, tilt=-10, curl=12, hands=("knife", (0.14, -0.38, 0.20)))),
              (0.92, dict(hips=(0.03, 0.72, 0.0))),
              (1.20, kneels(0.06, 0.54, turn=8, curl=22, lean=-10, nod=18, tilt=-4, hands=("collar_l", "hang")))]),
    Move("left_armpit", "The arm is lifted, the blade goes in under it.", "left", "alert",
         0.62, 1.6, 0.22, [0.48], 1.10, ["armpit_l"], looks="neck_l",
         left=[(0.22, On("side_l", (-0.2, 0.75, 0.63), 0.8, off=(-0.16, -0.10, 0.0), palm=(0.2, 0.7, 0.7)), "out"),
               (0.40, On("side_l", (-0.2, 0.75, 0.63), 0.8, off=(-0.16, 0.08, 0.0), palm=(0.2, 0.7, 0.7))),
               (0.86, On("side_l", (-0.2, 0.75, 0.63), 0.8, off=(-0.14, 0.02, 0.0), palm=(0.2, 0.7, 0.7))), (1.10, OPENS)],
         right=stab(0.32, 0.48, 0.80, 0.98, "armpit_l", (-0.24, 0.40, 0.88), 0.13, 0.22, off=(0, -0.02, 0)),
         man=[(0.14, {}), (0.30, dict(curl=2, shake=-26, hands=((-0.20, 0.02, 0.36), (0.12, -0.24, 0.24)))),
              (0.46, dict(hands=((-0.22, 0.12, 0.34), (0.12, -0.24, 0.24)))),
              (0.57, dict(hips=(0.06, 0.89, 0), lean=14, bank=4, nod=-16, shake=-10)),
              (0.82, dict(hips=(0.07, 0.78, 0.0), lean=4, hands=((-0.34, -0.10, 0.24), (0.20, -0.34, 0.20)))),
              (1.10, kneels(0.04, 0.56, turn=4, curl=16, lean=-10, nod=14, hands=("armpit_l", "hang")))]),
    Move("left_skull", "The weapon is held off, the blade goes up behind the ear.", "left", "alert",
         0.58, 1.6, 0.22, [0.48], 1.08, ["skull"], looks="neck_l",
         left=[(0.22, On("chest", (0.0, 0.3, 0.95), 0.8, off=(-0.24, -0.10, 0.02), palm=(0.95, -0.2, 0.0)), "out"),
               (0.84, On("chest", (0.0, 0.3, 0.95), 0.8, off=(-0.20, -0.12, 0.02), palm=(0.95, -0.2, 0.0))), (1.08, OPENS)],
         right=stab(0.32, 0.48, 0.76, 0.94, "skull", (-0.40, 0.68, 0.60), 0.11, 0.20, off=(0.02, 0, -0.03)),
         man=[(0.14, {}), (0.30, dict(twist=6, shake=14, nod=4, hands=((0.04, -0.28, 0.38), (0.18, -0.32, 0.20)))), (0.46, {}),
              (0.55, dict(hips=(0.03, 0.89, 0.03), nod=-16, curl=-6, tilt=10, shake=4, hands=((0.0, -0.36, 0.34), (0.26, -0.34, 0.14)))),
              (0.80, dict(hips=(0.03, 0.76, 0.02), curl=8, nod=4)),
              (1.08, sags(0.60, 0.06, turn=10, curl=20, nod=22, feet=((-0.13, 0.12, 0.14), (0.15, 0.12, -0.34)), feet_turn=(0, 50),
                          hands=("hang", "hang")))]),
    Move("left_back", "Pulled by the weapon past the blade: it goes in between the shoulders.", "left", "alert",
         0.60, 1.65, 0.22, [0.50], 1.14, ["back_l"], looks="neck_l",
         left=[(0.22, On("chest", (0.0, 0.2, 0.98), 0.9, off=(-0.22, -0.12, 0.0), palm=(0.9, -0.3, 0.3)), "out"),
               (0.90, On("chest", (0.0, 0.2, 0.98), 0.9, off=(-0.18, -0.16, 0.0), palm=(0.9, -0.3, 0.3))), (1.14, OPENS)],
         right=stab(0.34, 0.50, 0.84, 1.02, "back_l", (-0.86, 0.22, 0.46), 0.13, 0.20),
         man=[(0.14, {}), (0.32, dict(hips=(-0.03, 0.89, 0.04), twist=26, curl=12, nod=0, hands=((-0.02, -0.30, 0.44), (0.18, -0.32, 0.26)))),
              (0.48, {}), (0.58, dict(hips=(-0.03, 0.90, 0.10), curl=-18, twist=16, nod=-24, hands=((-0.20, -0.26, 0.36), (0.36, -0.18, 0.10)))),
              (0.86, dict(hips=(0, 0.78, 0.08), curl=-4, nod=-8)),
              (1.14, kneels(0.12, 0.55, turn=10, curl=16, nod=16, hands=("hang", "hang")))]),

    # ---- he is taken from his right: the left hand behind him, the blade before his face
    Move("right_throat", "The head is held from behind, the blade drawn across the throat.", "right", "calm",
         0.58, 2.1, 0.28, [0.70], 1.56, ["throat"], looks="neck_r",
         left=[(0.28, HIND_RIGHT, "out"), (1.30, HIND_RIGHT), (1.62, On("back", (0.2, 0.45, 0.87), 0.6)), (1.78, OPENS)],
         right=[(0.40, Held((0.34, -0.10, 0.44), (-0.45, 0.35, 0.8)))]
         + [(0.62, Blade("throat_l", (-0.10, 0.12, 0.98), 0.150, 0.62, (-1, 0, 0))), (0.84, Blade("throat_r", (-0.10, 0.12, 0.98), TIP - 0.012, 0.62, (-1, 0, 0)), "hit"),
            (1.02, Held((0.38, -0.24, 0.30), (-0.4, 0.45, 0.8)), "out"), (1.6, Held((0.35, -0.36, 0.30), (-0.4, 0.5, 0.75)))],
         man=[(0.16, {}), (0.34, dict(hips=(0, 0.94, 0.02), nod=-12, curl=-4, hands=((-0.24, -0.08, 0.26), (0.24, -0.08, 0.28)))),
              (0.60, dict(nod=-20)), (0.84, dict(nod=-30, curl=-8, hands=("throat", "throat"))),
              (1.12, dict(hips=(0, 0.82, 0.02), curl=8, nod=-4)),
              (1.56, kneels(0.06, 0.53, turn=8, curl=22, nod=18))]),
    Move("right_neck", "Held by the nape, the blade into the near side of the neck.", "right", "calm",
         0.58, 1.9, 0.26, [0.54], 1.40, ["neck_r"], looks="neck_r",
         left=[(0.26, On("nape", (0.35, 0.25, 0.9), 0.9, off=(0, 0.02, 0)), "out"), (1.16, On("nape", (0.35, 0.25, 0.9), 0.9, off=(0, 0.02, 0))),
               (1.46, On("back", (0.2, 0.45, 0.87), 0.6)), (1.62, OPENS)],
         right=stab(0.38, 0.54, 0.96, 1.14, "neck_r", (-0.22, 0.20, 0.95), 0.12, 0.22, off=(0, 0, 0.02)),
         man=[(0.16, {}), (0.32, dict(shake=20, nod=6, curl=4, hands=((-0.20, -0.12, 0.26), (0.26, -0.10, 0.26)))), (0.52, {}),
              (0.62, dict(hips=(-0.04, 0.93, 0), lean=-10, tilt=-14, shake=8, nod=-8, hands=((-0.24, -0.02, 0.24), "knife"))),
              (0.98, dict(hips=(-0.04, 0.80, 0.0), tilt=-4, curl=10)),
              (1.40, kneels(0.05, 0.53, turn=6, curl=20, tilt=8, nod=16, hands=("hang", "neck_r")))]),
    Move("right_solar", "The hand on the back, the blade under the ribs and up.", "right", "calm",
         0.62, 1.95, 0.26, [0.46], 1.46, ["solar"], looks="neck_r",
         left=[(0.26, On("back_r", (0.2, 0.35, 0.91), 0.6), "out"), (1.22, On("back_r", (0.2, 0.35, 0.91), 0.6)),
               (1.52, On("back", (0.2, 0.5, 0.85), 0.5)), (1.66, OPENS)],
         right=stab(0.30, 0.46, 1.02, 1.22, "solar", (-0.62, 0.54, 0.56), 0.14, 0.20),
         man=[(0.16, {}), (0.30, dict(shake=24, hands=((-0.22, -0.24, 0.22), (0.26, -0.22, 0.24)))), (0.44, {}),
              (0.56, dict(hips=(0, 0.92, -0.08), turn=10, curl=28, nod=-18, shake=10, hands=("knife", "knife"))),
              (1.02, dict(hips=(0, 0.78, -0.04), curl=32, nod=8)),
              (1.46, kneels(0.04, 0.53, turn=12, curl=30, nod=24, shake=0, hands=("belly", "belly")))]),
    Move("right_collar", "Held by the far shoulder, the blade falls behind the collarbone.", "right", "calm",
         0.56, 1.9, 0.28, [0.58], 1.40, ["collar_r"], reverse=True, looks="neck_r",
         left=[(0.28, On("nape", (0.3, 0.2, 0.93), 0.7, off=(-0.05, -0.06, 0.0)), "out"), (1.18, On("nape", (0.3, 0.2, 0.93), 0.7, off=(-0.05, -0.06, 0.0))),
               (1.46, On("back", (0.2, 0.45, 0.87), 0.6)), (1.62, OPENS)],
         right=[(0.36, Held((0.28, 0.20, 0.34), (-0.2, -0.4, 0.9)))]
         + stab(0.44, 0.58, 1.00, 1.18, "collar_r", (-0.10, -0.94, 0.32), 0.14, 0.18),
         man=[(0.16, {}), (0.34, dict(shake=22, nod=-4, hands=((-0.22, -0.20, 0.24), (0.24, -0.14, 0.26)))), (0.56, {}),
              (0.66, dict(hips=(-0.02, 0.86, 0), lean=12, tilt=10, shake=6, curl=8, nod=-8, hands=((-0.26, -0.14, 0.22), "knife"))),
              (1.00, dict(hips=(-0.02, 0.76, 0.0))),
              (1.40, kneels(0.05, 0.53, turn=8, curl=22, lean=8, nod=20, hands=("hang", "collar_r")))]),

    Move("right_gun_neck", "The weapon is swept down, the blade goes into the neck.", "right", "alert",
         0.62, 1.65, 0.22, [0.50], 1.14, ["neck_r"], looks="neck_r",
         left=[(0.22, On("side_r", (0.55, 0.0, 0.83), 0.8, off=(0.12, -0.10, 0.02), palm=(0.25, -0.95, 0.1)), "out"),
               (0.40, On("side_r", (0.55, -0.1, 0.83), 0.8, off=(0.12, -0.24, 0.02), palm=(0.25, -0.95, 0.1))),
               (0.90, On("side_r", (0.55, -0.1, 0.83), 0.8, off=(0.10, -0.22, 0.02), palm=(0.25, -0.95, 0.1))), (1.16, OPENS)],
         right=[(0.28, Held((0.38, -0.04, 0.32), (-0.5, 0.2, 0.8)))]
         + stab(0.36, 0.50, 0.86, 1.04, "neck_r", (-0.42, 0.10, 0.90), 0.12, 0.20, off=(0, 0, 0.02)),
         man=[(0.14, {}), (0.30, dict(twist=22, shake=20, curl=14, hands=((-0.02, -0.44, 0.34), (0.18, -0.48, 0.20)))), (0.48, {}),
              (0.58, dict(hips=(-0.04, 0.87, 0), lean=-12, tilt=-14, shake=6, nod=-10, hands=((-0.10, -0.40, 0.30), "knife"))),
              (0.88, dict(hips=(-0.04, 0.76, 0.0), curl=12, twist=8)),
              (1.14, sags(0.60, 0.04, turn=8, curl=18, tilt=4, nod=16, feet=((-0.13, 0.12, 0.14), (0.15, 0.12, -0.34)), feet_turn=(0, 50),
                          hands=("hang", "neck_r")))]),
    Move("right_armpit", "The arm is pushed up from the grip, the blade goes in under it.", "right", "alert",
         0.62, 1.6, 0.22, [0.46], 1.10, ["armpit_r"], looks="neck_r",
         left=[(0.22, On("side_r", (0.3, 0.7, 0.65), 0.8, off=(0.02, -0.12, 0.02), palm=(0.1, 0.65, 0.75)), "out"),
               (0.38, On("side_r", (0.3, 0.7, 0.65), 0.8, off=(0.02, 0.04, 0.02), palm=(0.1, 0.65, 0.75))),
               (0.84, On("side_r", (0.3, 0.7, 0.65), 0.8, off=(0.02, 0.0, 0.02), palm=(0.1, 0.65, 0.75))), (1.10, OPENS)],
         right=stab(0.30, 0.46, 0.78, 0.96, "armpit_r", (-0.32, 0.38, 0.87), 0.13, 0.22, off=(0.02, -0.03, 0.0)),
         man=[(0.14, {}), (0.28, dict(shake=24, curl=2, hands=((-0.08, -0.18, 0.42), (0.26, -0.06, 0.22)))), (0.44, {}),
              (0.55, dict(hips=(-0.06, 0.89, 0), lean=-14, bank=-4, nod=-16, shake=8, hands=((-0.16, -0.22, 0.36), (0.34, 0.02, 0.18)))),
              (0.80, dict(hips=(-0.06, 0.77, 0.0), lean=-2, hands=((-0.24, -0.36, 0.22), (0.34, -0.20, 0.16)))),
              (1.10, kneels(0.04, 0.56, turn=6, curl=16, lean=8, nod=14, hands=("hang", "armpit_r")))]),
    Move("right_belly", "The barrel is passed, the blade goes into the belly and up, twice.", "right", "alert",
         0.62, 1.75, 0.22, [0.42, 0.70], 1.24, ["belly", "solar"], looks="neck_r",
         left=[(0.22, On("back_r", (0.25, 0.35, 0.9), 0.6), "out"), (1.02, On("back_r", (0.25, 0.35, 0.9), 0.6)), (1.28, OPENS)],
         right=[(0.24, Blade("belly", (-0.72, 0.30, 0.62), TIP + 0.20, 0.42)), (0.42, Blade("belly", (-0.72, 0.30, 0.62), TIP - 0.13, 0.42), "hit"),
                (0.56, Blade("belly", (-0.72, 0.30, 0.62), TIP + 0.06, 0.42), "out"), (0.70, Blade("solar", (-0.60, 0.56, 0.57), TIP - 0.14, 0.70), "hit"),
                (0.94, Blade("solar", (-0.60, 0.56, 0.57), TIP - 0.14, 0.70)), (1.12, Blade("solar", (-0.60, 0.56, 0.57), TIP + 0.16, 0.70), "out")],
         man=[(0.14, {}), (0.28, dict(twist=0, shake=22)), (0.40, {}),
              (0.50, dict(hips=(0, 0.86, -0.08), turn=10, curl=26, nod=-16, shake=8, hands=((-0.12, -0.36, 0.34), (0.20, -0.40, 0.22)))),
              (0.68, dict(curl=22)), (0.78, dict(hips=(0, 0.85, -0.10), curl=34, nod=-6, hands=("knife", "knife"))),
              (0.98, dict(hips=(0, 0.74, -0.06), curl=34, nod=10)),
              (1.24, kneels(0.03, 0.54, turn=12, curl=30, nod=24, shake=0, hands=("belly", "belly")))]),
    Move("right_nape", "Bent down by the neck, the blade falls into the nape.", "right", "alert",
         0.62, 1.7, 0.24, [0.60], 1.20, ["nape"], reverse=True, looks="nape",
         left=[(0.24, On("back_r", (0.3, 0.2, 0.93), 0.8, off=(0, 0.10, 0)), "out"), (0.98, On("back_r", (0.3, 0.2, 0.93), 0.8, off=(0, 0.10, 0))), (1.22, OPENS)],
         right=[(0.36, Held((0.26, 0.16, 0.38), (-0.2, -0.5, 0.85)))]
         + stab(0.46, 0.60, 0.88, 1.06, "nape", (-0.42, -0.84, 0.34), 0.12, 0.18),
         man=[(0.16, {}), (0.36, dict(hips=(0, 0.86, -0.08), turn=18, curl=34, nod=16, twist=0, hands=((-0.12, -0.36, 0.38), (0.16, -0.40, 0.26)))),
              (0.58, dict(curl=38)), (0.68, dict(hips=(0, 0.82, -0.06), curl=30, nod=-4, hands=((-0.26, -0.30, 0.30), (0.26, -0.34, 0.26)))),
              (0.90, dict(hips=(0, 0.70, 0.0), curl=30, nod=10, hands=("hang", "hang"))),
              (1.20, kneels(0.08, 0.52, turn=20, curl=32, nod=24))]),

    # ---- he sits or squats
    Move("low_behind_throat", "Over the man who sits: the hand on the mouth, the blade across the throat.", "behind", "low",
         0.52, 2.2, 0.32, [0.78], 1.66, ["throat"], looks="crown",
         left=[(0.32, MOUTH_BEHIND, "out"), (1.40, MOUTH_BEHIND), (1.72, SHOULDER_BEHIND), (1.88, OPENS)],
         right=[(0.44, Held((0.32, -0.12, 0.44), (-0.75, 0.15, 0.6))),
                (0.58, Blade("throat_l", (-0.93, 0.05, 0.30), 0.150, 0.72, (0, 0, -1), off=(0.05, 0.0, 0.10)))]
         + slash("throat_l", "throat_r", 0.72, 0.94, (-0.93, 0.05, 0.30), (0, 0, -1))
         + [(1.14, Held((0.40, -0.18, 0.38), (-0.6, 0.35, 0.7)), "out"), (1.7, Held((0.36, -0.34, 0.32), (-0.4, 0.5, 0.75)))],
         man=[(0.20, {}), (0.38, dict(curl=0, nod=-26, hands=("arm", "arm"))), (0.72, dict(curl=-6, nod=-32)),
              (0.96, dict(nod=-38, hands=("arm", "throat"))), (1.24, dict(curl=4, nod=-18, hands=("throat", "throat"))),
              (1.66, dict(curl=26, nod=14))]),
    Move("low_behind_collar", "Over the man who sits: the blade straight down behind the collarbone.", "behind", "low",
         0.52, 1.8, 0.30, [0.56], 1.30, ["collar_r"], reverse=True, looks="crown",
         left=[(0.30, On("chin", (0.95, 0.1, -0.1), 0.7), "out"), (1.04, On("chin", (0.95, 0.1, -0.1), 0.7)), (1.36, SHOULDER_BEHIND), (1.52, OPENS)],
         right=[(0.34, Held((0.24, 0.02, 0.40), (-0.2, -0.7, 0.65)))]
         + stab(0.42, 0.56, 0.96, 1.14, "collar_r", (-0.14, -0.97, 0.14), 0.14, 0.18),
         man=[(0.18, {}), (0.36, dict(curl=4, nod=-20, tilt=-10, hands=("arm", "arm"))), (0.54, {}),
              (0.64, dict(curl=10, lean=10, nod=-14, tilt=4, hands=("arm", "knife"))), (0.96, dict(curl=16, nod=-4)),
              (1.30, dict(curl=34, lean=8, nod=16, hands=("floor", "collar_r")))]),
    Move("low_front_throat", "Before the man who sits: the head pressed back, the blade into the throat.", "front", "low",
         0.60, 1.8, 0.30, [0.58], 1.28, ["throat"], looks="throat",
         left=[(0.30, On("forehead", (0.25, 0.9, 0.35), 0.6), "out"), (1.00, On("forehead", (0.25, 0.9, 0.35), 0.6)), (1.32, SHOULDER_FRONT), (1.48, OPENS)],
         right=stab(0.42, 0.58, 0.90, 1.08, "throat", (-0.24, -0.10, 0.96), 0.11, 0.22),
         man=[(0.18, {}), (0.36, dict(turn=0, curl=-4, nod=-26, hands=((-0.28, -0.06, 0.28), (0.28, -0.06, 0.28)))), (0.56, dict(nod=-30)),
              (0.66, dict(turn=-4, curl=-8, nod=-34, hands=("knife", "knife"))), (0.96, dict(curl=6, nod=-16)),
              (1.28, dict(turn=8, curl=28, nod=12, hands=("throat", "throat")))]),
    Move("low_front_heart", "Before the man who sits: held by the shoulder, the blade into the chest.", "front", "low",
         0.62, 1.8, 0.28, [0.50], 1.28, ["heart"], looks="chest",
         left=[(0.28, On("shoulder_r", (0.15, -0.2, 0.97), 0.9), "out"), (1.02, On("shoulder_r", (0.15, -0.2, 0.97), 0.9)), (1.34, On("shoulder_r", (0.15, 0.1, 0.98), 0.6)), (1.50, OPENS)],
         right=stab(0.34, 0.50, 0.92, 1.12, "heart", (-0.20, -0.36, 0.91), 0.14, 0.22),
         man=[(0.16, {}), (0.34, dict(turn=4, curl=4, nod=-22, hands=((-0.28, -0.12, 0.28), (0.28, -0.14, 0.28)))), (0.48, {}),
              (0.58, dict(turn=0, curl=14, nod=-26, hands=("knife", "arm"))), (0.94, dict(curl=18, nod=-4)),
              (1.28, dict(turn=10, curl=34, nod=20, hands=("heart", "heart")))]),
    Move("low_left_neck", "By the man who sits: the hand on the mouth, the blade into the neck.", "left", "low",
         0.58, 1.8, 0.30, [0.58], 1.28, ["neck_l"], looks="neck_l",
         left=[(0.30, On("mouth", (0.0, 0.05, 1.0), 0.55), "out"), (1.02, On("mouth", (0.0, 0.05, 1.0), 0.55)), (1.34, On("chest", (0.0, 0.0, 1.0), 0.6)), (1.50, OPENS)],
         right=stab(0.42, 0.58, 0.90, 1.08, "neck_l", (-0.36, -0.36, 0.86), 0.12, 0.22),
         man=[(0.18, {}), (0.36, dict(curl=8, nod=-18, tilt=6, hands=("arm", "arm"))), (0.56, {}),
              (0.66, dict(lean=10, tilt=14, nod=-18)), (0.94, dict(tilt=4, hands=("hang", "arm"))),
              (1.28, dict(curl=30, lean=6, tilt=-6, nod=12, hands=("neck_l", "floor")))]),
    Move("low_left_nape", "By the man who sits: the head bent, the blade into the nape.", "left", "low",
         0.56, 1.7, 0.28, [0.54], 1.18, ["nape"], reverse=True, looks="neck_l",
         left=[(0.28, On("mouth", (0.0, 0.05, 1.0), 0.6), "out"), (0.96, On("mouth", (0.0, 0.05, 1.0), 0.6)), (1.24, OPENS)],
         right=[(0.32, Held((0.30, 0.06, 0.38), (-0.35, -0.6, 0.7)))]
         + stab(0.40, 0.54, 0.84, 1.02, "nape", (-0.50, -0.78, 0.36), 0.12, 0.18),
         man=[(0.18, {}), (0.36, dict(curl=20, nod=4, hands=("arm", "arm"))), (0.52, dict(nod=8)),
              (0.62, dict(curl=8, nod=-14, hands=((-0.26, -0.28, 0.24), (0.26, -0.28, 0.24)))),
              (1.18, dict(curl=36, nod=20, hands=("floor", "floor")))]),
    Move("low_right_throat", "By the man who sits: the head held, the blade drawn across the throat.", "right", "low",
         0.58, 1.9, 0.30, [0.66], 1.36, ["throat"], looks="neck_r",
         left=[(0.30, On("hind", (0.25, 0.35, 0.9), 0.7), "out"), (1.12, On("hind", (0.25, 0.35, 0.9), 0.7)), (1.42, On("back", (0.2, 0.2, 0.96), 0.6)), (1.58, OPENS)],
         right=[(0.42, Held((0.34, -0.14, 0.44), (-0.45, 0.2, 0.85))), (0.58, Blade("throat_l", (-0.10, -0.12, 0.98), 0.150, 0.58, (-1, 0, 0))),
                (0.80, Blade("throat_r", (-0.10, -0.12, 0.98), TIP - 0.012, 0.58, (-1, 0, 0)), "hit"),
                (0.98, Held((0.38, -0.24, 0.32), (-0.4, 0.45, 0.8)), "out"), (1.4, Held((0.35, -0.36, 0.30), (-0.4, 0.5, 0.75)))],
         man=[(0.18, {}), (0.36, dict(curl=6, nod=-22, hands=((-0.26, -0.16, 0.26), (0.26, -0.16, 0.28)))), (0.58, dict(nod=-28)),
              (0.80, dict(curl=0, nod=-34, hands=("throat", "throat"))), (1.04, dict(curl=14, nod=-10)),
              (1.36, dict(curl=34, nod=16))]),
    Move("low_right_collar", "By the man who sits: the blade down behind the collarbone.", "right", "low",
         0.56, 1.7, 0.28, [0.54], 1.20, ["collar_r"], reverse=True, looks="neck_r",
         left=[(0.28, On("nape", (0.3, 0.0, 0.95), 0.9), "out"), (0.96, On("nape", (0.3, 0.0, 0.95), 0.9)), (1.24, OPENS)],
         right=[(0.32, Held((0.26, 0.04, 0.40), (-0.2, -0.6, 0.75)))]
         + stab(0.40, 0.54, 0.86, 1.04, "collar_r", (-0.10, -0.96, 0.24), 0.14, 0.18),
         man=[(0.18, {}), (0.36, dict(curl=10, nod=-8, shake=16, hands=((-0.24, -0.20, 0.26), (0.24, -0.16, 0.28)))), (0.52, {}),
              (0.62, dict(lean=12, nod=-12, tilt=8, shake=4, hands=((-0.26, -0.22, 0.24), "knife"))), (0.88, dict(curl=18)),
              (1.20, dict(curl=34, lean=8, nod=18, hands=("floor", "collar_r")))]),
]
