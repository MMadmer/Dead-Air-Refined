"""Makes the clip of the first person hands for the landing roll.

The motion of the whole body is the section [landing_roll] of items_anm_landing_roll.ltx, which the engine reads as well:
where the palms are over the ground and where the eye is at every moment. This tool puts the arms of the hands rig before
that eye, so the palms rest on the very place of the ground the body has them at, and adds what only the clip has: how the
hands are turned and how far the fingers are bent.

    python tools/animation/landing_roll_hands.py [--sheet picture.png]

--sheet draws what the eye sees at every moment: the ground, the arms and the legs.
"""
import argparse
import configparser
import math
import os
import struct

import numpy as np

from pda_hands_da import encode_motion, fk, frame, load_rig, mat_to_quat, rot_axis, twist, wrap, write_omf

HERE = os.path.dirname(os.path.abspath(__file__))
GAMEDATA = os.path.join(HERE, "..", "..", "packaging", "dead-air-x64", "compatibility", "gamedata")
TABLE = os.path.join(GAMEDATA, "configs", "items", "items", "items_anm_landing_roll.ltx")
CLIP = os.path.join(GAMEDATA, "meshes", "anomaly_weapons", "hud_hands_animation", "landing_roll.omf")
RIG = os.path.join(HERE, "data", "da_hands_rig.json")

FPS = 30
STANDING_EYE = 1.656  # camera_height_factor of the height of the standing body
SHOULDERS = np.array([0.0, -0.2, -0.04])  # the root of the arms before the eye: aside, up, ahead
REACH = 0.985  # of the length of a straight arm

# Where the fingers point and where the palm looks, on the ground (aside, height, way) or before the eye (aside, up,
# ahead), and how far the fingers are bent against the rig's own pose. A line for each hand and moment; the left hand's
# are written as those of a right one, mirrored.
GROUND, EYE = "ground", "eye"
TURNS = {
    "right": [
        (0.00, EYE, (-0.2, 0.5, 0.85), (-0.1, -0.85, 0.5), 0.6),
        (0.10, GROUND, (-0.25, 0.25, 0.95), (0.0, -1.0, 0.2), 0.2),
        (0.15, GROUND, (-0.3, 0.0, 0.95), (0.0, -1.0, 0.0), 0.12),
        (0.27, GROUND, (-0.35, 0.0, 0.93), (0.0, -1.0, 0.0), 0.15),
        (0.33, EYE, (-0.93, 0.25, 0.2), (0.1, -0.35, -0.93), 1.1),
        (0.47, EYE, (-0.95, 0.2, 0.15), (0.05, -0.3, -0.95), 1.25),
        (0.62, EYE, (-0.55, 0.45, 0.7), (-0.35, -0.85, 0.3), 0.8),
        (0.70, EYE, (-0.35, 0.45, 0.82), (-0.3, -0.85, 0.4), 0.55),
        (0.78, EYE, (-0.3, 0.25, 0.92), (-0.4, -0.9, 0.1), 0.7),
        (0.88, EYE, (-0.25, 0.0, 0.95), (-0.7, -0.7, 0.0), 1.0),
        (1.20, EYE, (-0.1, -0.7, 0.7), (-0.95, -0.2, 0.0), 1.0),
    ],
    "left": [
        (0.00, EYE, (-0.2, 0.45, 0.87), (-0.1, -0.87, 0.45), 0.7),
        (0.10, GROUND, (-0.2, 0.25, 0.95), (0.0, -1.0, 0.2), 0.2),
        (0.15, GROUND, (-0.25, 0.0, 0.97), (0.0, -1.0, 0.0), 0.12),
        (0.27, GROUND, (-0.1, 0.0, 1.0), (0.0, -1.0, 0.0), 0.12),
        (0.40, GROUND, (0.6, 0.0, 0.8), (0.0, -1.0, 0.0), 0.2),
        (0.54, GROUND, (0.4, 0.2, 0.9), (0.0, -1.0, 0.2), 0.4),
        (0.70, GROUND, (0.2, 0.0, 0.98), (0.0, -1.0, 0.0), 0.2),
        (0.78, EYE, (-0.2, 0.3, 0.93), (-0.3, -0.9, 0.2), 0.7),
        (0.88, EYE, (-0.35, 0.3, 0.88), (-0.45, -0.85, 0.2), 0.8),
        (1.20, EYE, (-0.1, -0.7, 0.7), (-0.95, -0.2, 0.0), 1.0),
    ],
}


class Keys:
    """A curve through its keys that never runs past them (Fritsch and Butland); the engine's RollMotion has the same."""

    def __init__(self, x, y):
        self.x, self.y = np.asarray(x, float), np.asarray(y, float)
        h = np.diff(self.x)
        d = np.diff(self.y) / h
        m = np.zeros(len(self.x))
        m[0], m[-1] = d[0], d[-1]
        for k in range(1, len(m) - 1):
            if d[k - 1] * d[k] > 0:
                m[k] = 3 * (h[k - 1] + h[k]) / ((2 * h[k] + h[k - 1]) / d[k - 1] + (h[k] + 2 * h[k - 1]) / d[k])
        self.m = m

    def __call__(self, t):
        k = min(max(int(np.searchsorted(self.x, t, "right")) - 1, 0), len(self.x) - 2)
        h = self.x[k + 1] - self.x[k]
        s = min(max((t - self.x[k]) / h, 0.0), 1.0)
        a, b, ma, mb = self.y[k], self.y[k + 1], self.m[k] * h, self.m[k + 1] * h
        return a + s * (ma + s * (3 * (b - a) - 2 * ma - mb + s * (2 * (a - b) + ma + mb)))


def read_table(path):
    ini = configparser.ConfigParser(comment_prefixes=(";",), interpolation=None)
    ini.read(path, encoding="utf-8")
    rows = {k: [float(v) for v in line.split(",")] for k, line in ini["landing_roll"].items()}
    moments = rows.pop("moments")
    return moments, {name: Keys(moments, values) for name, values in rows.items()}


def eye_at(rows, t):
    """-> (place, frame): rows of the frame are the right, the up and the ahead of the eye in (aside, height, way)."""
    turn, bank = math.radians(rows["eye_turn"](t)), math.radians(rows["eye_bank"](t))
    R = rot_axis((0, 0, 1), -bank) @ rot_axis((1, 0, 0), turn)
    return np.array([0.0, rows["eye_height"](t) * STANDING_EYE, rows["eye_way"](t)]), R


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


def turn_of_hand(side, rows, t):
    """-> (where the fingers point, where the palm looks, the bend of the fingers), before the eye."""
    keys = TURNS[side]
    k = min(max(sum(1 for key in keys if key[0] <= t) - 1, 0), len(keys) - 2)
    share = min(max((t - keys[k][0]) / (keys[k + 1][0] - keys[k][0]), 0.0), 1.0)
    share = share * share * (3 - 2 * share)
    mirror = np.array([-1.0, 1.0, 1.0]) if side == "left" else np.ones(3)

    def seen(key):
        _, space, fingers, palm, bend = key
        fingers, palm = unit(fingers) * mirror, unit(palm) * mirror
        if space == GROUND:
            _, R = eye_at(rows, t)
            fingers, palm = R @ fingers, R @ palm
        return fingers, palm, bend

    (fa, pa, ba), (fb, pb, bb) = seen(keys[k]), seen(keys[k + 1])
    return unit(fa + (fb - fa) * share), unit(pa + (pb - pa) * share), ba + (bb - ba) * share


class Arms:
    def __init__(self, rig):
        self.rig = rig
        self.by_name = {b["name"]: b for b in rig}
        bind = {}
        for b in rig:
            if b["parent"]:
                Rp, Pp = bind[b["parent"]]
                bind[b["name"]] = (b["bind_R"] @ Rp, b["bind_T"] @ Rp + Pp)
            else:
                bind[b["name"]] = (b["bind_R"], b["bind_T"])
        self.bind = bind
        self.sides = {"left": self.measure("l"), "right": self.measure("r")}

    def measure(self, s):
        at = {name: self.bind[f"{s}_{name}"][1] for name in ("upperarm", "forearm", "hand")}
        upper, lower = at["forearm"] - at["upperarm"], at["hand"] - at["forearm"]
        knuckles = [self.bind[f"bip01_{s}_finger{i}"][1] for i in (1, 2, 3, 4)]
        fingers = np.mean(knuckles, 0) - at["hand"]
        across = knuckles[0] - knuckles[3]  # from the little finger to the index one
        palm = np.cross(fingers, across) * (1 if s == "r" else -1)
        fingers_of = [b["name"] for b in self.rig if b["name"].startswith((f"bip01_{s}_finger", f"{s}_finger"))]
        return {"prefix": s, "upper": np.linalg.norm(upper), "lower": np.linalg.norm(lower),
                "upper_frame": frame(upper, lower), "lower_frame": frame(lower, -upper),
                "hand_frame": frame(fingers, palm), "fingers": fingers_of}

    def pose(self, targets):
        """targets: {side: (wrist, fingers, palm, bend)} before the eye -> {bone: (local R, local T)}, left short by."""
        world, local, short = {}, {}, 0.0
        for b in self.rig:
            local[b["name"]] = (b["bind_R"], b["bind_T"])
        local["bip01"] = (self.bind["bip01"][0], SHOULDERS)
        for b in self.rig:  # the bones above the arms stand as in the bind pose
            Rl, Tl = local[b["name"]]
            Rp, Pp = world.get(b["parent"], (np.eye(3), np.zeros(3)))
            world[b["name"]] = (Rl @ Rp, Tl @ Rp + Pp)

        def put(name, R):
            Rp, Pp = world[self.by_name[name]["parent"]]
            T = self.by_name[name]["bind_T"]
            world[name] = (R, T @ Rp + Pp)
            local[name] = (R @ Rp.T, T)

        for side, (wrist, fingers, palm, bend) in targets.items():
            m = self.sides[side]
            s, a, b = m["prefix"], m["upper"], m["lower"]
            out = 1.0 if side == "right" else -1.0
            # The shoulder goes along with an arm that reaches far.
            clavicle = f"{s}_clavicle"
            shoulder = world[f"{s}_upperarm"][1]
            far = np.linalg.norm(wrist - shoulder) - (a + b) * 0.9
            if far > 0:
                root = world[clavicle][1]
                was, now = unit(shoulder - root), shoulder + unit(wrist - shoulder) * min(far, 0.08) - root
                axis = np.cross(was, unit(now))
                if np.linalg.norm(axis) > 1e-6:
                    angle = math.asin(min(np.linalg.norm(axis), 1.0))
                    put(clavicle, world[clavicle][0] @ rot_axis(unit(axis), angle))
                    Rp, Pp = world[clavicle]
                    shoulder = self.by_name[f"{s}_upperarm"]["bind_T"] @ Rp + Pp
            way = wrist - shoulder
            length = np.linalg.norm(way)
            reach = min(max(length, 0.12), (a + b) * REACH)
            short = max(short, length - reach)
            along = way / length
            pole = np.array([0.75 * out, -0.65, -0.15])
            pole = unit(pole - (pole @ along) * along)
            x = (a * a + reach * reach - b * b) / (2 * reach)
            elbow = shoulder + along * x + pole * math.sqrt(max(a * a - x * x, 0.0))
            hand = shoulder + along * reach
            put(f"{s}_upperarm", self.bind[f"{s}_upperarm"][0] @ m["upper_frame"].T @ frame(elbow - shoulder, hand - elbow))
            put(f"{s}_forearm", self.bind[f"{s}_forearm"][0] @ m["lower_frame"].T @ frame(hand - elbow, shoulder - elbow))
            put(f"{s}_hand", self.bind[f"{s}_hand"][0] @ m["hand_frame"].T @ frame(fingers, palm))
            # Half of what the wrist is turned about the forearm by lies in the skin of the forearm.
            axis = np.array([1.0, 0.0, 0.0])
            turned = wrap(twist(local[f"{s}_hand"][0], axis) - twist(self.by_name[f"{s}_hand"]["bind_R"], axis))
            R, T = local[f"{s}_forearm_twist"]
            local[f"{s}_forearm_twist"] = (R @ rot_axis(axis, turned * 0.5), T)
            for name in m["fingers"]:
                R, T = self.by_name[name]["bind_R"], self.by_name[name]["bind_T"]
                # The turn of a joint is the shortest one that takes the bone above on to this one, and a twist.
                swing = np.cross((1.0, 0.0, 0.0), R[0])
                size = np.linalg.norm(swing)
                if size < 1e-6:
                    continue
                angle = math.atan2(size, R[0][0])
                share = bend if "finger0" not in name else 0.5 + 0.5 * bend
                local[name] = (R @ rot_axis(swing / size, angle * (share - 1.0)), T)
        return local, short


def make(rows, length):
    rig = load_rig(RIG)
    arms = Arms(rig)
    frames = int(round(length * FPS)) + 1
    Q = {b["name"]: np.zeros((frames, 4)) for b in rig}
    T = {b["name"]: np.zeros((frames, 3)) for b in rig}
    for f in range(frames):
        t = f / FPS
        eye, R = eye_at(rows, t)
        targets = {}
        for side in ("left", "right"):
            wrist = np.array([rows[f"{side}_hand_{k}"](t) for k in ("aside", "height", "way")])
            targets[side] = (R @ (wrist - eye), *turn_of_hand(side, rows, t))
        local, short = arms.pose(targets)
        if short > 0.02:
            print(f"{t:.2f} s: an arm is {short * 100:.0f} cm short of its place")
        for name, (Rl, Tl) in local.items():
            q = mat_to_quat(Rl)
            if f and q @ Q[name][f - 1] < 0:
                q = -q
            Q[name][f], T[name][f] = q, Tl
    return rig, frames, {name: (Q[name], T[name]) for name in Q}


def write(rig, frames, motion):
    # Plays once and holds its last pose, as the other clips of these hands do.
    blob = struct.pack("<IHH4fI", 2, 0, 0, 1.0, 0.0, 8.0, 8.0, 0)
    names = [b["name"] for b in rig]
    os.makedirs(os.path.dirname(CLIP), exist_ok=True)
    size = write_omf(CLIP, 4, names, [{"name": "landing_roll", "blob": blob}],
                     [encode_motion("landing_roll", frames, [motion[n] for n in names])])
    print(f"{os.path.relpath(CLIP)}: {frames} frames, {size} bytes")


def sheet(path, rows, moments, rig, frames, motion):
    from PIL import Image, ImageDraw

    half = math.tan(math.radians(75) / 2)
    columns, wide, high = 6, 320, 180
    picture = Image.new("RGB", (columns * wide, -(-len(moments) // columns) * high), "white")
    for number, t in enumerate(moments):
        shot = Image.new("RGB", (wide - 2, high - 2), (244, 244, 240))
        draw = ImageDraw.Draw(shot)
        eye, R = eye_at(rows, t)

        def seen(point):
            return (wide / 2 + point[0] / point[2] / half * high / 2, high / 2 - point[1] / point[2] / half * high / 2)

        def line(points, color, width):
            for a, b in zip(points, points[1:]):
                parts = [a + (b - a) * s for s in np.linspace(0, 1, 12)]
                for p, q in zip(parts, parts[1:]):
                    if p[2] > 0.03 and q[2] > 0.03:
                        thick = max(int(width / half * high / 2 / min(p[2], q[2])), 1)
                        draw.line([seen(p), seen(q)], fill=color, width=min(thick, 60))

        for way in np.arange(-3, 7, 0.5):
            line([R @ (np.array([x, 0, way]) - eye) for x in np.linspace(-3, 3, 7)], "#bbbbbb", 0)
        for x in np.arange(-3, 3.1, 0.5):
            line([R @ (np.array([x, 0, way]) - eye) for way in np.linspace(-3, 7, 21)], "#bbbbbb", 0)
        for side, sign, color in (("left", -1, "#8c564b"), ("right", 1, "#a0a030")):
            foot = np.array([0.11 * sign, rows[f"{side}_foot_height"](t), rows[f"{side}_foot_way"](t)])
            hip = np.array([0.1 * sign, rows["hips_height"](t), rows["hips_way"](t)])
            turn = math.radians(rows["hips_turn"](t))
            ahead = np.array([0, -math.sin(turn), math.cos(turn)])
            way = foot - hip
            pole = unit(ahead - (ahead @ unit(way)) * unit(way))
            knee = hip + way / 2 + pole * math.sqrt(max(0.43 ** 2 - (way @ way) / 4, 0))
            angle = math.radians(rows[f"{side}_foot_turn"](t))
            toe = foot + 0.18 * np.array([0, -math.sin(angle), math.cos(angle)])
            line([R @ (p - eye) for p in (hip, knee, foot, toe)], color, 0.09)
        W = fk(rig, motion, min(int(round(t * FPS)), frames - 1))
        for s, color in (("l", "#2060c0"), ("r", "#c02020")):
            line([W[f"{s}_{n}"][1] for n in ("upperarm", "forearm", "hand")], color, 0.07)
            for i in (1, 2, 3, 4):
                chain = [f"{s}_hand"] + [f"bip01_{s}_finger{i}{j}" for j in ("", "1", "2")]
                line([W[n][1] for n in chain], color, 0.018)
            line([W[n][1] for n in (f"{s}_hand", f"{s}_finger0", f"{s}_finger01", f"{s}_finger02")], "black", 0.02)
        draw.text((4, 2), f"{t:.2f}", fill="black")
        picture.paste(shot, (number % columns * wide, number // columns * high))
    picture.save(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sheet")
    asked = parser.parse_args()
    moments, rows = read_table(TABLE)
    made = make(rows, moments[-1])
    write(*made)
    if asked.sheet:
        sheet(asked.sheet, rows, moments, *made)
