"""Makes the paired kills with a knife: the table both bodies move by, and the clips of the first person hands.

    python tools/animation/knife_kills.py [--only knife_behind_throat] [--sheet folder]

The motions themselves are in knife_kills_moves.py. A motion there says what the hands do to the man and when: the palm on
his mouth, the blade into the side of his neck; and what his body does. This tool stands both bodies before each other,
finds where the hands are at every moment, and writes
  configs/items/items/items_anm_knife_kills.ltx   the rows of the two bodies (docs/dead-air/MODDING.md, "Knife kills"),
  meshes/anomaly_weapons/hud_hands_animation/knife_kills.omf   the hands and the knife before the eye.
It names the arms that are too short for what they are to reach and the bodies that are bent as no body is. --sheet draws every
motion: what the eye sees, and both bodies from the side.

Places are to the right, up and ahead, in metres. The space of the pair begins on the ground under the one with the knife and
looks at the man; the space of the man begins under him and looks where he looks.
"""
import argparse
import json
import math
import multiprocessing
import os

import numpy as np

import body_motion_hands as clips
from body_motion_hands import CLIPS, FPS, HERE, LEG, RIG, TABLES, Arms, Faults, Keys, unit
from ogf_bones import set_hpb
from pda_hands_da import fk, load_rig, mat_to_quat, quat_to_mat, rot_axis, twist, wrap

TABLE = os.path.join(TABLES, "items_anm_knife_kills.ltx")
OMF = os.path.join(CLIPS, "knife_kills.omf")

STANDS = {k: np.array(v) for k, v in json.load(open(os.path.join(HERE, "data", "person_stands.json"))).items()}
GRIP = json.load(open(os.path.join(HERE, "data", "da_knife_grip.json")))
GUN_R = np.array(GRIP["gun_in_hand"]["R"]).reshape(3, 3)
GUN_T = np.array(GRIP["gun_in_hand"]["T"])
FINGERS = {name: np.array(R).reshape(3, 3) for name, R in GRIP["fingers"].items()}
IN_GUN = set_hpb(math.radians(10), 0, 0)  # item_orientation of the knives

TIP = 0.171  # of the blade of the shortest knife, from its guard
HANDLE = -0.040  # the middle of the handle, that lies in the palm, from there too
EYE = 1.656
FACE = 0.37  # from the eye to the middle of his head at the least
SLEEVE = 0.34  # and to the bone of his upper arm
FOREARM = 0.20  # and to those between his elbow and his fingers
NECK = STANDS["bip01_neck"][1]
HEADING = {"behind": 0.0, "front": 180.0, "left": -90.0, "right": 90.0}  # where the man looks

# On a man that stands: the bone, the place and what looks out of him there.
CONTACTS = {
    "mouth": ("bip01_head", (0, 1.690, 0.105), (0, 0, 1)),
    "chin": ("bip01_head", (0, 1.650, 0.095), (0, -0.4, 0.9)),
    "forehead": ("bip01_head", (0, 1.800, 0.100), (0, 0.25, 1)),
    "crown": ("bip01_head", (0, 1.860, -0.01), (0, 1, 0)),
    "hind": ("bip01_head", (0, 1.750, -0.105), (0, 0.1, -1)),
    "skull": ("bip01_head", (0, 1.665, -0.085), (0, -0.5, -1)),
    "nape": ("bip01_neck", (0, 1.625, -0.080), (0, 0, -1)),
    "throat": ("bip01_neck", (0, 1.600, 0.055), (0, 0, 1)),
    "throat_l": ("bip01_neck", (-0.055, 1.605, 0.030), (-0.8, 0, 0.6)),
    "throat_r": ("bip01_neck", (0.055, 1.605, 0.030), (0.8, 0, 0.6)),
    "neck_l": ("bip01_neck", (-0.070, 1.620, -0.005), (-1, 0, 0)),
    "neck_r": ("bip01_neck", (0.070, 1.620, -0.005), (1, 0, 0)),
    "collar_l": ("bip01_spine2", (-0.095, 1.545, 0.030), (0, 1, 0)),
    "collar_r": ("bip01_spine2", (0.095, 1.545, 0.030), (0, 1, 0)),
    "shoulder_l": ("bip01_neck", (-0.190, 1.575, -0.010), (-0.3, 1, 0)),
    "shoulder_r": ("bip01_neck", (0.190, 1.575, -0.010), (0.3, 1, 0)),
    "side_l": ("bip01_neck", (-0.260, 1.470, 0.000), (-1, 0, 0)),
    "side_r": ("bip01_neck", (0.260, 1.470, 0.000), (1, 0, 0)),
    "chest": ("bip01_spine1", (0, 1.430, 0.130), (0, 0, 1)),
    "heart": ("bip01_spine1", (-0.060, 1.360, 0.130), (0, 0, 1)),
    "solar": ("bip01_spine1", (-0.010, 1.230, 0.130), (0, 0, 1)),
    "belly": ("bip01_spine", (0, 1.110, 0.130), (0, 0, 1)),
    "back": ("bip01_spine1", (0, 1.420, -0.140), (0, 0, -1)),
    "back_l": ("bip01_spine1", (-0.080, 1.400, -0.140), (0, 0, -1)),
    "back_r": ("bip01_spine1", (0.080, 1.400, -0.140), (0, 0, -1)),
    "kidney_l": ("bip01_spine", (-0.100, 1.140, -0.115), (-0.4, 0, -1)),
    "kidney_r": ("bip01_spine", (0.100, 1.140, -0.115), (0.4, 0, -1)),
    "ribs_l": ("bip01_spine1", (-0.165, 1.290, 0.010), (-1, 0, 0)),
    "ribs_r": ("bip01_spine1", (0.165, 1.290, 0.010), (1, 0, 0)),
    "armpit_l": ("bip01_spine1", (-0.165, 1.420, 0.000), (-1, 0, 0)),
    "armpit_r": ("bip01_spine1", (0.165, 1.420, 0.000), (1, 0, 0)),
}

# How his body stands: the same rows the engine reads, and where his hands are, by name or by place.
CALM = dict(hips=(0, 0.950, 0), turn=0, bank=0, yaw=0, curl=0, lean=0, twist=0, nod=0, tilt=0, shake=0,
            feet=((-0.12, 0.12, -0.02), (0.13, 0.12, 0.02)), feet_turn=(0, 0), hands=("hang", "hang"))
ALERT = dict(CALM, hips=(0, 0.900, 0), turn=4, curl=10, twist=12, nod=-4,
             feet=((-0.13, 0.12, 0.20), (0.15, 0.12, -0.20)), feet_turn=(0, 8), hands=("gun", "gun"))
# Sits or squats: only what is above his hips is his to give.
LOW = dict(CALM, hips=(0, 0.480, -0.12), turn=10, curl=16, nod=-14, feet=((-0.16, 0.12, 0.16), (0.16, 0.12, -0.16)),
           hands=("knees", "knees"))
BACK = ("bip01_spine", "bip01_spine1", "bip01_spine2", "bip01_neck", "bip01_head")
OF_HEAD = {"bip01_neck": 0.4, "bip01_head": 0.6}


def turned(forward=0.0, bank=0.0, yaw=0.0):
    """Degrees. The top goes forward, then to the right, and then the whole turns to the right."""
    return (rot_axis((1, 0, 0), math.radians(forward)) @ rot_axis((0, 0, 1), -math.radians(bank))
            @ rot_axis((0, 1, 0), math.radians(yaw)))


def smooth(s):
    return s * s * (3 - 2 * s)


EASES = {"smooth": smooth, "hit": lambda s: s ** 2.2, "out": lambda s: 1 - (1 - s) ** 2.2, "even": lambda s: s}


class Man:
    """The one who is killed, by the rows of his keys."""

    def __init__(self, move):
        self.at = np.array([0.0, 0.0, move.distance])
        self.faces = turned(yaw=HEADING[move.side])
        self.low = move.low
        keys, now = [], dict(LOW if move.low else ALERT if move.alert else CALM)
        for t, change in move.man:
            now = {**now, **change}
            keys.append((t, now))
        if keys[0][0] > 0:
            keys.insert(0, (0.0, dict(LOW if move.low else ALERT if move.alert else CALM)))
        self.keys = keys
        self.moments = [t for t, _ in keys]
        rows = {name: [k[name] for _, k in keys]
                for name in ("turn", "bank", "yaw", "curl", "lean", "twist", "nod", "tilt", "shake")}
        for i, axis in enumerate(("aside", "height", "way")):
            rows[f"hips_{axis}"] = [k["hips"][i] for _, k in keys]
            for side, name in enumerate(("left", "right")):
                rows[f"{name}_foot_{axis}"] = [k["feet"][side][i] for _, k in keys]
        for side, name in enumerate(("left", "right")):
            rows[f"{name}_foot_turn"] = [k["feet_turn"][side] for _, k in keys]
        self.rows = rows
        self.curves = {name: Keys(self.moments, values) for name, values in rows.items()}

    def value(self, name, t):
        return self.curves[name](min(t, self.moments[-1]))

    def bones(self, t):
        """-> {bone: (R, P)}: R turns what is told of a man that stands. In his own space."""
        v = lambda name: self.value(name, t)
        R = turned(v("turn"), v("bank"), v("yaw"))
        P = np.array([v("hips_aside"), v("hips_height"), v("hips_way")])
        out, below = {"bip01_pelvis": (R, P)}, "bip01_pelvis"
        for bone in BACK:
            P = P + (STANDS[bone] - STANDS[below]) @ R
            own = OF_HEAD.get(bone, 0.0)
            R = turned((v("curl")) / 5 + v("nod") * own, v("lean") / 5 + v("tilt") * own,
                       v("twist") / 5 + v("shake") * own) @ R
            out[bone] = (R, P)
            below = bone
        return out

    def contact(self, name, t):
        """-> (the place, what looks out there, how the bone is turned), in the space of the pair."""
        bone, place, out = CONTACTS[name]
        R, P = self.bones(t)[bone]
        p = P + (np.array(place, float) - STANDS[bone]) @ R
        return p @ self.faces + self.at, unit(out) @ R @ self.faces, R @ self.faces

    def own(self, p):
        return (np.asarray(p, float) - self.at) @ self.faces.T

    def shoulder(self, side, t):
        R, P = self.bones(t)["bip01_neck"]
        return P + (STANDS[f"bip01_{'lr'[side]}_upperarm"] - STANDS["bip01_neck"]) @ R, R

    def from_sleeve(self, eye, t):
        """How the eye stands to the nearest of his upper arms, as they hang, flat, and how far."""
        t = min(t, self.moments[-1])
        eye, best = self.own(eye), None
        for side in (0, 1):
            shoulder, R = self.shoulder(side, t)
            along = np.array([(-0.08, 0.08)[side], -0.26, 0.0]) @ R
            place = shoulder + along * np.clip((eye - shoulder) @ along / (along @ along), 0, 1)
            way = eye - place
            if best is None or np.linalg.norm(way) < best[1]:
                best = way, np.linalg.norm(way)
        return unit(best[0] * (1, 0, 1)) @ self.faces, best[1]

    def from_forearm(self, eye, t):
        """How far the eye is from the nearest of his forearms and hands."""
        t = min(t, self.moments[-1])
        eye, flat, best = self.own(eye), turned(yaw=self.value("yaw", t)), math.inf
        for side, name in enumerate(("left", "right")):
            shoulder, _ = self.shoulder(side, t)
            wrist = np.array([self.value(f"{name}_hand_{axis}", t) for axis in ("aside", "height", "way")])
            along = wrist - shoulder
            far = np.linalg.norm(along)
            along /= far
            # The elbow hangs down and out of the line between the two.
            out = np.array([(-0.5, 0.5)[side], -0.85, 0.0]) @ flat
            out = unit(out - along * (out @ along))
            elbow = shoulder + along * far / 2 + out * math.sqrt(max(0.27 ** 2 - (far / 2) ** 2, 0.0))
            fore = (wrist - elbow) * 1.35
            place = elbow + fore * np.clip((eye - elbow) @ fore / (fore @ fore), 0, 1)
            best = min(best, np.linalg.norm(eye - place))
        return best

    def hand(self, side, spec, t, hands):
        """Where the hand is at a key, in his own space."""
        s = (-1, 1)[side]
        shoulder, R = self.shoulder(side, t)
        flat = turned(yaw=self.value("yaw", t))
        if isinstance(spec, tuple):  # from between the shoulders, along the chest
            p = self.bones(t)["bip01_neck"][1] + np.array(spec, float) @ R
        elif spec == "hang":
            p = shoulder + np.array([0.07 * s, -0.50, 0.08]) @ flat
        elif spec == "gun":
            p = self.bones(t)["bip01_neck"][1] + np.array([(-0.07, 0.13)[side], (-0.24, -0.30)[side], (0.46, 0.22)[side]]) @ R
        elif spec == "knees":
            p = np.array([0.20 * s, 0.50, 0.24])
        elif spec == "floor":
            p = np.array([shoulder[0] + 0.06 * s, 0.10, shoulder[2] + 0.20])
        elif spec in ("arm", "knife"):  # of the other: what holds him, or what cuts him
            p = self.own(hands(("left", "right")[spec == "knife"], t)) + np.array([0.0, -0.05, 0.0])
        else:
            place, out, _ = self.contact(spec, t)
            p = self.own(place + out * 0.05) + np.array([0.035 * s, -0.02 * side, 0]) @ flat
        way = p - shoulder
        far = np.linalg.norm(way)
        return shoulder + way * min(far, 0.50) / far


class Spec:
    """What a hand does at a key; the place lives with what it is told from."""

    touches = False


class Rest(Spec):
    """Before the eye: where the wrist is, where the fingers point, where the palm looks."""

    def __init__(self, place, fingers=(-0.2, 0.5, 0.85), palm=(-0.9, -0.3, 0.2), bend=0.8):
        self.place, self.fingers, self.palm, self.bend = map(np.array, (place, fingers, palm, bend))

    def __call__(self, scene, t):
        eye, R = scene.eye(t)
        return eye + self.place @ R, scene.arms.turn_of("left", unit(self.fingers) @ R, unit(self.palm) @ R), float(self.bend)


class On(Spec):
    """The palm lies on him. `fingers`: where they point, in the space of the pair as he stands."""

    touches = True

    def __init__(self, contact, fingers, bend=0.8, off=(0, 0, 0), gap=0.03, palm=None):
        self.contact, self.fingers, self.bend, self.off, self.gap, self.palm = contact, fingers, bend, off, gap, palm

    def __call__(self, scene, t):
        place, out, R = scene.man.contact(self.contact, t)
        to_pair = scene.man.faces.T @ R  # from the pair with a man that stands to the pair as he is bent now
        fingers = unit(self.fingers) @ to_pair
        out = out if self.palm is None else -unit(self.palm) @ to_pair
        fingers = unit(fingers - (fingers @ out) * out)
        wrist = place + np.array(self.off, float) @ to_pair + out * self.gap - fingers * 0.085
        return wrist, scene.arms.turn_of("left", fingers, -out), self.bend


class Held(Spec):
    """The knife before the eye: the place of the fist, and where the blade looks."""

    def __init__(self, place, blade=(-0.25, 0.75, 0.6)):
        self.place, self.blade, self.turn = np.array(place, float), unit(blade), None

    def __call__(self, scene, t):
        eye, R = scene.eye(t)
        if self.turn is None:
            self.turn = scene.roll(eye + self.place @ R, self.blade @ R, t) @ R.T
        return eye + self.place @ R, self.turn @ R


class Blade(Spec):
    """The knife at him: `at` is so far along the blade, `way` is where the blade looks in the space of the pair at the moment
    `ref`; from then on it goes along with him. `edge`: where the edge looks, otherwise the arm decides."""

    def __init__(self, contact, way, at, ref, edge=None, off=(0, 0, 0)):
        self.contact, self.way, self.at, self.ref, self.edge, self.off, self.turn = contact, unit(way), at, ref, edge, off, None
        self.touches = at < TIP

    def __call__(self, scene, t):
        if self.turn is None:
            place, _, R = scene.man.contact(self.contact, self.ref)
            fist = place - self.way * self.at
            turn = (scene.roll(fist, self.way, self.ref) if self.edge is None else scene.edged(self.way, unit(self.edge)))
            self.turn = turn @ R.T
        place, _, R = scene.man.contact(self.contact, t)
        turn = self.turn @ R
        return place + np.array(self.off, float) @ scene.man.faces.T @ R - turn[2] * self.at, turn


LEFT_LOW = Rest((-0.24, -0.62, 0.18))
RIGHT_LOW = Held((0.27, -0.62, 0.16))


def stab(wind, enters, holds, leaves, contact, way, depth=0.13, back=0.24, off=(0, 0, 0), out=0.16):
    """The keys of a thrust: drawn back, in, held there, out again."""
    at = lambda far: Blade(contact, way, far, enters, off=off)
    keys = [(wind, at(TIP + back)), (enters, at(TIP - depth), "hit")]
    if holds > enters:
        keys.append((holds, at(TIP - depth)))
    if leaves:
        keys.append((leaves, at(TIP + out), "out"))
    return keys


class Scene:
    """Both bodies of one motion."""

    def __init__(self, rig, move):
        self.rig, self.move, self.arms = rig, move, Arms(rig)
        self.man = Man(move)
        self.reverse = move.reverse
        self.lean = {}
        self.strikes_low = CONTACTS[move.wounds[0]][1][1] < 1.35
        self.make_eye()
        self.keys = {side: [(k[0], k[1], k[2] if len(k) > 2 else "smooth") for k in getattr(move, side)]
                     for side in ("left", "right")}
        for side, low in (("left", LEFT_LOW), ("right", RIGHT_LOW)):
            if self.keys[side][0][0] > 0:
                self.keys[side].insert(0, (0.0, low, "smooth"))
            if self.keys[side][-1][0] < move.seconds:
                self.keys[side].append((move.seconds, low, "smooth"))
        for _ in range(9):
            self.lean_to_hands()
            self.make_eye()
        self.make_hands_of_man()

    # ---- the eye and the body of the one with the knife

    def make_eye(self):
        """The view comes along with what is done: near as he takes hold, down as the man sinks, and back."""
        move, man = self.move, self.man
        extra = {name: Keys([t for t, _ in move.eye], [v.get(name, 0.0) for _, v in move.eye]) if len(move.eye) > 1 else None
                 for name in ("way", "height", "aside", "bank", "turn")}
        fine = np.arange(0, move.seconds + 0.001, 0.01)
        neck0 = man.contact("nape", 0)[0][1]
        first, blow, go = move.takes, move.enters[0], move.lets_go
        leaves = max(move.seconds - 0.42, go)
        lines = {name: [] for name in ("way", "height", "aside", "bank", "turn")}
        for t in fine:
            back = smooth(min(max((t - leaves) / max(move.seconds - leaves, 0.01), 0), 1))
            comes = smooth(min(t / first, 1))
            sinks = max(neck0 - man.contact("nape", min(t, go))[0][1], 0)
            low = 0.40 if move.low else 0.0
            height = EYE - low * comes - 0.035 * comes - 0.42 * sinks
            way = 0.07 * comes
            for at in move.enters:
                push = math.exp(-((t - at) / 0.07) ** 2)
                way += 0.035 * push
                height -= 0.012 * push
            value = {"way": way, "height": height, "aside": 0.0,
                     "bank": sum(2.4 * math.exp(-((t - at) / 0.09) ** 2) for at in move.enters)}
            for name in value:
                value[name] += extra[name](t) if extra[name] else 0.0
            goal = man.contact(move.looks, min(t, go))[0]
            eye = np.array([value["aside"], value["height"], value["way"]])
            down = math.degrees(math.atan2(eye[1] - goal[1], max(goal[2] - eye[2], 0.25)))
            value["turn"] = min(max(down, -10), 48) * 0.8 * comes + (extra["turn"](t) if extra["turn"] else 0.0)
            rests = {"way": 0.0, "height": EYE, "aside": 0.0, "bank": 0.0, "turn": 0.0}
            for name in lines:
                lines[name].append(value[name] + (rests[name] - value[name]) * back)
        kernel = np.exp(-(np.arange(-15, 16) / 6.0) ** 2)
        kernel /= kernel.sum()
        for name in ("turn", "height"):
            lines[name] = np.convolve(np.pad(lines[name], 15, "edge"), kernel, "valid")
        for name, more in self.lean.items():
            lines[name] = np.asarray(lines[name]) + more
        # The moments of the rows: evenly, and the blows themselves.
        count = max(int(round(move.seconds / 0.11)), 8)
        moments = sorted({round(float(t), 2) for t in np.linspace(0, move.seconds, count + 1)} | {round(t, 2) for t in move.enters})
        moments = [t for i, t in enumerate(moments) if i == 0 or t in move.enters or t - moments[i - 1] > 0.035]
        moments[-1] = round(move.seconds, 2)
        self.moments = moments
        at = lambda name: [round(float(np.interp(t, fine, lines[name])), 4) for t in moments]
        self.rows = {"eye_height": at("height"), "eye_way": at("way"), "eye_aside": at("aside"),
                     "eye_turn": [round(v, 1) for v in at("turn")], "eye_bank": [round(v, 1) for v in at("bank")]}
        self.curves = {name: Keys(moments, values) for name, values in self.rows.items()}

        # His legs and his hips keep under the eye; nobody but his shadow shows them.
        rows = self.rows
        steps = [smooth(min(t / 0.25, 1)) * (1 - smooth(min(max((t - leaves) / (move.seconds - leaves + 0.01), 0), 1)))
                 for t in moments]
        rows["travel"] = [0.0 for _ in moments]
        rows["hips_height"] = [round(0.93 - (EYE - h) * 0.72 - 0.02 * s, 3) for h, s in zip(rows["eye_height"], steps)]
        rows["hips_way"] = [round(w - 0.10 - 0.55 * max(EYE - h, 0) * 0.5 * s, 3)
                            for w, h, s in zip(rows["eye_way"], rows["eye_height"], steps)]
        rows["hips_turn"] = [round(6 * s + 30 * max(EYE - h, 0), 1) for h, s in zip(rows["eye_height"], steps)]
        rows["curl"] = [round(10 * s + 20 * max(EYE - h, 0), 1) for h, s in zip(rows["eye_height"], steps)]
        rows["left_foot_height"] = [round(0.10 + 0.10 * math.sin(math.pi * min(t / 0.25, 1)), 3) for t in moments]
        rows["left_foot_way"] = [round(max(w, 0) * 0.8 + 0.20 * s, 3) for w, s in zip(rows["hips_way"], steps)]
        rows["right_foot_height"] = [0.10 for _ in moments]
        rows["right_foot_way"] = [round(max(w, 0) * 0.8 - 0.20 * s, 3) for w, s in zip(rows["hips_way"], steps)]

    def eye(self, t):
        t = min(max(t, 0), self.move.seconds)
        v = lambda name: self.curves[name](t)
        R = rot_axis((0, 0, 1), -math.radians(v("eye_bank"))) @ rot_axis((1, 0, 0), math.radians(v("eye_turn")))
        return np.array([v("eye_aside"), v("eye_height"), v("eye_way")]), R

    def lean_to_hands(self):
        """The body goes as far as the arms ask it to, keeps the face out of the eye, and the look keeps the hands in sight."""
        fine = np.arange(0, self.move.seconds + 0.001, 0.01)
        for keys in self.keys.values():
            for key in keys:
                key[1].turn = None
        shift, down = np.zeros((len(fine), 3)), np.zeros(len(fine))
        at = np.arange(0, len(fine), 3)
        ends = np.clip(np.minimum(fine / 0.12, (self.move.seconds - fine) / 0.25), 0, 1)
        for i in at:
            t = fine[i]
            eye, R = self.eye(t)
            for side in ("left", "right"):
                m = self.arms.sides[side]
                keys = self.keys[side]
                wrist = self.hand(side, t)[0]
                shoulder = eye + shift[i] + (clips.SHOULDERS + self.arms.bind[f"{m['prefix']}_upperarm"][1]
                                             - self.arms.bind["bip01"][1]) @ R
                way = wrist - shoulder
                far = np.linalg.norm(way)
                over = far - (m["upper"] + m["lower"]) * 0.97 - 0.03
                if over > 0:
                    shift[i] += way / far * over
                touches = any(key[1].touches
                              for key in keys if abs(key[0] - t) < 0.12)
                if touches:
                    way = wrist - eye
                    low = math.degrees(math.atan2(-way[1], max(math.hypot(way[0], way[2]), 0.05)))
                    down[i] = max(down[i], low - 25 - self.curves["eye_turn"](t))
            way = self.man.contact("mouth", t)[0] - eye - shift[i]
            face_low = math.degrees(math.atan2(-way[1], max(math.hypot(way[0], way[2]), 0.05)))
            down[i] = min(down[i], max(face_low + (30 if self.strikes_low else 23) - self.curves["eye_turn"](t), -4))
            face = self.man.contact("crown", t)[0] - np.array([0, 0.12, 0]) - eye - shift[i]
            near = np.linalg.norm(face)
            if t < self.move.lets_go and near < FACE:
                shift[i] -= face / near * (FACE - near)
            if t < self.move.lets_go:
                away, near = self.man.from_sleeve(eye + shift[i], t)
                shift[i] += away * max(SLEEVE - near, 0.0)
        kernel = np.exp(-(np.arange(-18, 19) / 8.0) ** 2)
        kernel /= kernel.sum()
        for name, values in (("aside", shift[at, 0]), ("height", shift[at, 1]), ("way", shift[at, 2]), ("turn", down[at])):
            line = np.interp(fine, fine[at], values)
            line = np.convolve(np.pad(line, 18, "edge"), kernel, "valid") * 1.1
            self.lean[name] = (self.lean.get(name, 0.0) + line) * ends ** 0.2
        self.lean["height"] = np.clip(self.lean["height"], -0.62, 0.12)
        self.lean["aside"] = np.clip(self.lean["aside"], -0.13, 0.13)
        self.lean["way"] = np.clip(self.lean["way"], -0.25, 0.34)
        self.lean["turn"] = np.clip(self.lean["turn"], -10, 30)

    # ---- the hands

    def hold_of(self, turn):
        """The turn of the hand that holds a knife turned so: the other way up in a fist with the blade under the little
        finger."""
        if self.reverse:
            turn = np.diag((-1.0, 1.0, -1.0)) @ turn
        return GUN_R.T @ IN_GUN.T @ turn

    def wrist_of(self, fist, turn):
        """Turned over, the handle lies in the palm as before: it is the blade that goes to the other side of the fist."""
        if self.reverse:
            fist = fist + 2 * HANDLE * turn[2]
        return fist - GUN_T @ self.hold_of(turn)

    def edged(self, blade, edge):
        """The knife whose blade looks there and whose edge, its lower side, there."""
        k = unit(blade)
        j = -(edge - (edge @ k) * k)
        j = unit(j)
        return np.stack([np.cross(j, k), j, k])

    def roll(self, fist, blade, t):
        """How the knife is turned about its blade so that the wrist is straight and the forearm not wrung."""
        eye, R = self.eye(t)
        k = unit(blade)
        side = unit(np.cross((0.0, 1.0, 0.0), k) if abs(k[1]) < 0.95 else np.cross((0.0, 0.0, 1.0), k))
        best, turn = 1e9, None
        m = self.arms.sides["right"]
        shoulder = eye + (clips.SHOULDERS + np.array([0.19, -0.03, 0.0])) @ R
        for angle in np.radians(np.arange(0, 360, 5)):
            i = side @ rot_axis(k, angle)
            K = np.stack([i, np.cross(k, i), k])
            hand = self.hold_of(K)
            wrist = self.wrist_of(fist, K)
            way = wrist - shoulder
            length = np.linalg.norm(way)
            along, reach = way / length, min(length, m["upper"] + m["lower"] - 0.01)
            pole = np.array([0.75, -0.65, -0.15]) @ R
            pole = unit(pole - (pole @ along) * along)
            x = (m["upper"] ** 2 + reach ** 2 - m["lower"] ** 2) / (2 * reach)
            elbow = shoulder + along * x + pole * math.sqrt(max(m["upper"] ** 2 - x * x, 0))
            forearm = unit(wrist - elbow)
            bent = math.degrees(math.acos(max(min(-hand[0] @ forearm, 1), -1)))
            # The forearm by itself, then what the hand is turned about it by.
            lower = self.arms.bind["r_forearm"][0] @ m["lower_frame"].T @ clips.frame(wrist - elbow, shoulder - elbow)
            axis = np.array([1.0, 0.0, 0.0])
            wrung = math.degrees(abs(wrap(twist(hand @ lower.T, axis) - twist(self.arms.by_name["r_hand"]["bind_R"], axis))))
            cost = bent + max(wrung - 60, 0) * 0.9 + wrung * 0.1
            if cost < best:
                best, turn = cost, K
        return turn

    def hand(self, side, t):
        """-> (the wrist, the turn of the hand, the bend or the turn of the knife), in the space of the pair."""
        keys = self.keys[side]
        k = max(min(sum(1 for key in keys if key[0] <= t) - 1, len(keys) - 2), 0)
        (ta, a, _), (tb, b, ease) = keys[k], keys[k + 1]
        s = EASES[ease](min(max((t - ta) / (tb - ta), 0.0), 1.0))
        A, B = a(self, t), b(self, t)
        if side == "left":
            (pa, ra, fa), (pb, rb, fb) = A, B
            return pa + (pb - pa) * s, between(ra, rb, s), fa + (fb - fa) * s
        (pa, ra), (pb, rb) = A, B
        turn = between(ra, rb, s)
        fist = pa + (pb - pa) * s
        return self.wrist_of(fist, turn), self.hold_of(turn), (fist, turn)

    def make_hands_of_man(self):
        """His hands at his keys: by then it is known what holds him."""
        man = self.man
        for side, name in enumerate(("left", "right")):
            places = [man.hand(side, key["hands"][side], t, lambda who, when: self.hand(who, when)[0]) for t, key in man.keys]
            for i, axis in enumerate(("aside", "height", "way")):
                man.rows[f"{name}_hand_{axis}"] = [p[i] for p in places]
                man.curves[f"{name}_hand_{axis}"] = Keys(man.moments, man.rows[f"{name}_hand_{axis}"])


def between(a, b, s):
    p, q = mat_to_quat(a), mat_to_quat(b)
    if p @ q < 0:
        q = -q
    m = p + (q - p) * s
    return quat_to_mat(m / np.linalg.norm(m))


def make(scene, faults):
    rig, move, arms = scene.rig, scene.move, scene.arms
    frames = int(round(move.seconds * FPS)) + 1
    Q = {b["name"]: np.zeros((frames, 4)) for b in rig}
    T = {b["name"]: np.zeros((frames, 3)) for b in rig}
    root = arms.bind["bip01"][0]
    for f in range(frames):
        t = f / FPS
        eye, R = scene.eye(t)
        lw, lr, bend = scene.hand("left", t)
        rw, rr, (fist, turn) = scene.hand("right", t)
        targets = {"left": ((lw - eye) @ R.T, lr @ R.T, bend), "right": ((rw - eye) @ R.T, rr @ R.T, FINGERS)}
        for side, (wrist, _, _) in targets.items():
            local, short = arms.pose({side: targets[side]})
            if short > 0.04:
                faults.add(t, f"the {side} arm is short", short)
        local, _ = arms.pose(targets)
        # The bone the knife hangs on goes with the fist.
        local["lead_gun"] = (IN_GUN.T @ turn @ R.T @ root.T, ((fist - eye) @ R.T - clips.SHOULDERS) @ root.T)
        for name, (Rl, Tl) in local.items():
            q = mat_to_quat(Rl)
            if f and q @ Q[name][f - 1] < 0:
                q = -q
            Q[name][f], T[name][f] = q, Tl
    return frames, {name: (Q[name], T[name]) for name in Q}


def check(scene, faults):
    man, move = scene.man, scene.move
    for t in np.arange(0, man.moments[-1] + 0.001, 0.02):
        hips = np.array([man.value(f"hips_{a}", t) for a in ("aside", "height", "way")])
        yaw = turned(yaw=man.value("yaw", t))
        for side, sign in (("left", -1), ("right", 1)):
            foot = np.array([man.value(f"{side}_foot_{a}", t) for a in ("aside", "height", "way")])
            leg = np.linalg.norm(foot - hips - np.array([0.12 * sign, 0, 0]) @ yaw)
            if not move.low and leg > 0.90:
                faults.add(t, f"his {side} leg is short", leg - 0.90)
    for t in np.arange(0, move.lets_go, 0.02):
        eye, _ = scene.eye(t)
        near = np.linalg.norm(man.contact("crown", t)[0] - np.array([0, 0.12, 0]) - eye)
        if near < FACE - 0.06:
            faults.add(t, "his head is in the eye", FACE - 0.06 - near)
        near = man.from_sleeve(eye, t)[1]
        if near < SLEEVE - 0.06:
            faults.add(t, "his arm is in the eye", SLEEVE - 0.06 - near)
        near = man.from_forearm(eye, t)
        if near < FOREARM:
            faults.add(t, "his forearm is in the eye", FOREARM - near)
    for t in np.arange(0, move.seconds, 0.02):
        hips = np.array([0, Keys(scene.moments, scene.rows["hips_height"])(t), Keys(scene.moments, scene.rows["hips_way"])(t)])
        for side, sign in (("left", -1), ("right", 1)):
            foot = np.array([0.11 * sign, 0.1, Keys(scene.moments, scene.rows[f"{side}_foot_way"])(t)])
            leg = np.linalg.norm(foot - hips - np.array([0.1 * sign, 0, 0]))
            if leg > LEG:
                faults.add(t, f"the {side} leg is short", leg - LEG)


# ---- the table

HEAD = """; The paired kills with a knife (docs/dead-air/MODDING.md, "Knife kills"): the motions of the one with the knife and of the man
; he kills. Written by tools/animation/knife_kills.py from knife_kills_moves.py, together with the clips of the hands.

[item_anm_knife_kills]
hands_position      = 0, 0, 0
hands_position_16x9 = 0, 0, 0
"""

COMMON = """
[knife_kills]
enabled             = true
hands               = item_anm_knife_kills
reach               = 1.75       ; metres between the two at the most
aside               = 40         ; degrees between the look and the way to the man
steps               = 0.35       ; metres one may stand higher than the other
comes_in            = 0.24       ; seconds until both stand as the motion has them
low_neck            = 1.3        ; metres: a man whose neck is lower sits or squats,
lying_neck          = 0.65       ; and one whose neck is lower than this lies
power               = 100        ; of the blow he dies of, in lives
impulse             = 45
kills               = {kills}

; Each motion: `side`: on which side of the man he is; `man`: how the man is taken by surprise (calm), stands ready to fight (alert),
; sits or squats (low). `distance`: between them, metres. `enters`: the moments the blade goes in; `lets_go`: the man dies and falls.
; `wound`: the bone the blade goes into each time. The clip of the hands is anm_ and the name.
; `look`: how far the view may be turned aside, up and down. The rows are those of the parkour; the man has his own section, told
; from where he stands and looks, with these besides: hips_yaw, back_twist to the right, back_lean to the right, head_nod
; forward, head_shake and head_tilt to the right. A man that sits keeps his legs and his hips.
"""

ORDER = ["travel", "eye_turn", "eye_height", "eye_way", "eye_aside", "eye_bank", "hips_turn", "hips_height", "hips_way", "hips_aside",
         "hips_bank", "hips_yaw", "curl", "back_twist", "back_lean", "head_nod", "head_shake", "head_tilt",
         "left_foot_height", "left_foot_way", "left_foot_aside", "left_foot_turn",
         "right_foot_height", "right_foot_way", "right_foot_aside", "right_foot_turn",
         "left_hand_aside", "left_hand_height", "left_hand_way", "right_hand_aside", "right_hand_height", "right_hand_way"]
NEEDED = {"travel", "eye_height", "eye_way", "hips_height", "hips_way", "left_foot_height", "left_foot_way", "right_foot_height",
          "right_foot_way"}
OF_MAN = {"turn": "hips_turn", "bank": "hips_bank", "yaw": "hips_yaw", "lean": "back_lean", "twist": "back_twist",
          "nod": "head_nod", "tilt": "head_tilt", "shake": "head_shake"}
OTHERWISE = {"left_foot_aside": -0.11, "right_foot_aside": 0.11}


def number(v, digits):
    text = f"{v:.{digits}f}".rstrip("0").rstrip(".")
    return "0" if text in ("-0", "") else text


def rows_text(moments, rows):
    lines = ["moments             = " + ", ".join(number(t, 2) for t in moments)]
    for name in ORDER:
        if name not in rows:
            continue
        digits = 1 if name.endswith(("turn", "bank", "yaw", "curl", "twist", "lean", "nod", "shake", "tilt")) else 3
        values = [number(v, digits) for v in rows[name]]
        if name not in NEEDED and all(abs(float(v) - OTHERWISE.get(name, 0.0)) < 1e-6 for v in values):
            continue
        lines.append(f"{name:<19} = " + ", ".join(values))
    return "\n".join(lines)


def section(scene):
    move, man = scene.move, scene.man
    rows = dict(scene.rows)
    for side in ("left", "right"):
        places = [scene.hand(side, t)[0] for t in scene.moments]
        for i, axis in enumerate(("aside", "height", "way")):
            rows[f"{side}_hand_{axis}"] = [p[i] for p in places]
    head = [f"side                = {move.side}", f"man                 = {', '.join(move.states)}",
            f"distance            = {number(move.distance, 2)}",
            f"enters              = {', '.join(number(t, 2) for t in move.enters)}",
            f"lets_go             = {number(move.lets_go, 2)}",
            f"wound               = {', '.join(CONTACTS[c][0] for c in move.wounds)}",
            f"look                = {move.look[0]}, {move.look[1]}"]
    his = {OF_MAN.get(name, name): values for name, values in man.rows.items()}
    his["travel"] = [0.0] * len(man.moments)
    his["eye_height"], his["eye_way"] = his["travel"], his["travel"]
    text = f"\n; {move.what}\n[{move.name}]\n" + "\n".join(head) + "\n" + rows_text(scene.moments, rows)
    return text + f"\n\n[{move.name}_man]\n" + rows_text(man.moments, his) + "\n"


# ---- the pictures

def sheet(path, scene, frames, made):
    from PIL import Image, ImageDraw

    move, man, rig = scene.move, scene.man, scene.rig
    columns, wide, high, tall = 6, 330, 220, 190
    times = sorted(set(np.linspace(0, move.seconds, 13 - len(move.enters)).tolist() + list(move.enters)))[:12]
    picture = Image.new("RGB", (columns * wide, 2 * (high + tall)), "white")
    f = high / 2 / math.tan(math.radians(62) / 2)
    BONE = {"l": "#4d7ba6", "r": "#b0713c"}

    def limb(a, b, length, pole):
        way = b - a
        along = unit(way)
        pole = unit(pole - (pole @ along) * along)
        return a + way / 2 + pole * math.sqrt(max(length ** 2 - (way @ way) / 4, 0))

    def body(t):
        bones = man.bones(min(t, man.moments[-1]))
        pair = lambda p: p @ man.faces + man.at
        lines = []
        R0, P0 = bones["bip01_pelvis"]
        ahead = R0[2]
        for side, s in enumerate("lr"):
            sign = (-1, 1)[side]
            hip = P0 + np.array([0.12 * sign, 0, 0]) @ R0
            name = ("left", "right")[side]
            foot = np.array([man.value(f"{name}_foot_{a}", t) for a in ("aside", "height", "way")])
            lines.append(([pair(p) for p in (hip, limb(hip, foot, 0.43, ahead + np.array([0.15 * sign, 0, 0])), foot)], BONE[s], 0.13))
        lines.append(([pair(P0), pair(bones["bip01_spine1"][1])], "#7a7a70", 0.30))
        lines.append(([pair(bones["bip01_spine1"][1]), pair(bones["bip01_neck"][1])], "#8b8b80", 0.34))
        for side, s in enumerate("lr"):
            name = ("left", "right")[side]
            shoulder, R = man.shoulder(side, min(t, man.moments[-1]))
            hand = np.array([man.value(f"{name}_hand_{a}", t) for a in ("aside", "height", "way")])
            elbow = limb(shoulder, hand, 0.27, np.array([0.5 * (-1, 1)[side], -0.8, -0.4]) @ R)
            lines.append(([pair(p) for p in (shoulder, elbow, hand)], BONE[s], 0.09))
        R, P = bones["bip01_head"]
        head = [pair(P + (np.array(p) - STANDS["bip01_head"]) @ R) for p in ((0, 1.75, 0.0), (0, 1.72, 0.12))]
        return lines, head

    for number_, t in enumerate(times):
        left, up = number_ % columns * wide, number_ // columns * (high + tall)
        shot = Image.new("RGB", (wide - 2, high - 2), (214, 218, 222))
        draw = ImageDraw.Draw(shot)
        eye, R = scene.eye(t)

        def seen(p):
            return (wide / 2 + p[0] / p[2] * f, high / 2 - p[1] / p[2] * f)

        def line(points, color, width):
            for a, b in zip(points, points[1:]):
                steps = [a + (b - a) * s for s in np.linspace(0, 1, 9)]
                for p, q in zip(steps, steps[1:]):
                    if p[2] > 0.06 and q[2] > 0.06:
                        thick = max(int(width * f / min(p[2], q[2])), 1)
                        draw.line([seen(p), seen(q)], fill=color, width=min(thick, 170))
                        r = min(thick, 170) / 2 - 0.5
                        draw.ellipse([seen(q)[0] - r, seen(q)[1] - r, seen(q)[0] + r, seen(q)[1] + r], fill=color)

        lines, head = body(t)
        look = lambda p: (p - eye) @ R.T
        for points, color, width in sorted(lines, key=lambda l: -np.mean([look(p)[2] for p in l[0]])):
            line([look(p) for p in points], color, width)
        c, nose = look(head[0]), look(head[1])
        for p, size, color in sorted(((c, 0.115, "#d9b38c"), (nose, 0.03, "#8a2b2b")), key=lambda v: -v[0][2]):
            if p[2] > 0.1:
                r = size * f / p[2]
                draw.ellipse([seen(p)[0] - r, seen(p)[1] - r * 1.2, seen(p)[0] + r, seen(p)[1] + r * 1.2], fill=color, outline="#444")
        W = fk(rig, made, min(int(round(t * FPS)), frames - 1))
        Rg, Pg = W["lead_gun"]
        K = IN_GUN @ Rg
        parts = []
        for s, color in (("l", "#2060c0"), ("r", "#c02020")):
            parts.append((W[f"{s}_hand"][1][2], [([W[f"{s}_{n}"][1] for n in ("upperarm", "forearm", "hand")], color, 0.075)]
                          + [([W[n][1] for n in [f"{s}_hand"] + [f"bip01_{s}_finger{i}{j}" for j in ("", "1", "2")]], color, 0.02)
                             for i in (1, 2, 3, 4)]
                          + [([W[n][1] for n in (f"{s}_hand", f"{s}_finger0", f"{s}_finger01", f"{s}_finger02")], "black", 0.02)]))
        for depth, drawn in sorted(parts, key=lambda p: -p[0]):
            for points, color, width in drawn:
                line(points, color, width)
            if drawn[0][1] == "#c02020":
                line([Pg - K[2] * 0.09, Pg + K[2] * 0.03], "#222222", 0.025)
                line([Pg + K[2] * 0.03, Pg + K[2] * TIP], "#f4f4f4", 0.02)
                line([Pg + K[2] * 0.03 - K[1] * 0.008, Pg + K[2] * TIP - K[1] * 0.008], "#ff30ff", 0.004)
        label = f"{t:.2f}" + (" ENTERS" if t in move.enters else "") + (f" {move.name}" if not number_ else "")
        draw.text((4, 2), label, fill="black")
        picture.paste(shot, (left, up))

        shot = Image.new("RGB", (wide - 2, tall - 2), (244, 244, 240))
        draw = ImageDraw.Draw(shot)
        flat = lambda p: (90 + p[2] * 92, tall - 10 - p[1] * 92)
        draw.line([(0, tall - 10), (wide, tall - 10)], fill="#777777")
        for points, color, width in lines:
            draw.line([flat(p) for p in points], fill=color, width=max(int(width * 40), 2))
        r = 9
        draw.ellipse([flat(head[0])[0] - r, flat(head[0])[1] - r - 2, flat(head[0])[0] + r, flat(head[0])[1] + r + 2], outline="black")
        draw.line([flat(head[0]), flat(head[1])], fill="#8a2b2b", width=3)
        draw.line([flat(eye), flat(eye + R[2] * 0.2)], fill="#ff7f0e", width=3)
        for s, color in (("l", "#2060c0"), ("r", "#c02020")):
            draw.line([flat(W[f"{s}_{n}"][1] @ R + eye) for n in ("upperarm", "forearm", "hand")], fill=color, width=3)
        draw.line([flat((Pg + K[2] * z) @ R + eye) for z in (-0.09, TIP)], fill="#ff30ff", width=2)
        picture.paste(shot, (left, up + high))
    picture.save(path)


def work(job):
    """One motion by itself, so that the motions are made side by side."""
    from knife_kills_moves import MOVES

    index, folder = job
    move, faults = MOVES[index], Faults()
    scene = Scene(load_rig(RIG), move)
    check(scene, faults)
    frames, made = make(scene, faults)
    if folder:
        sheet(os.path.join(folder, f"{move.name}.png"), scene, frames, made)
    return index, frames, made, section(scene), faults


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", help="look at the motions whose names have this in them, and write nothing")
    parser.add_argument("--sheet", help="the folder for the pictures")
    asked = parser.parse_args()
    from knife_kills_moves import MOVES

    jobs = [(i, asked.sheet) for i, move in enumerate(MOVES) if not asked.only or asked.only in move.name]
    with multiprocessing.Pool(min(len(jobs), 10)) as pool:
        done = pool.map(work, jobs, 1)
    for index, _, _, _, faults in done:
        if faults.of:
            print(MOVES[index].name)
            faults.tell()
    if not asked.only:
        names = [MOVES[index].name for index, *_ in done]
        text = HEAD + "".join(f"anm_{n[6:]:<15} = {n}\n" for n in names) + COMMON.format(kills=", ".join(names))
        text += "".join(part for _, _, _, part, _ in done)
        with open(TABLE, "w", encoding="utf-8", newline="\n") as file:
            file.write(text)
        print(f"{os.path.relpath(TABLE)}: {len(names)} motions, {len(text)} bytes")
        clips.write(load_rig(RIG), OMF, [(MOVES[index], frames, made) for index, frames, made, _, _ in done])
