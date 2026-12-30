"""Makes the clips of the first person hands for the motions of the whole body: the landing roll and the parkour.

A motion is a section of items_anm_landing_roll.ltx or items_anm_parkour.ltx, which the engine reads as well: where the
palms are and where the eye is at every moment. This tool puts the arms of the hands rig before that eye, so the palms rest
on the very place of the ground or of the obstacle the body has them at, and adds what only the clip has: how the hands are
turned and how far the fingers are bent.

    python tools/animation/body_motion_hands.py [--only parkour_vault_over] [--sheet folder]

It names the limbs that are too short for their places. --sheet draws every motion: the body from the side, and what the eye
sees.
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
TABLES = os.path.join(GAMEDATA, "configs", "items", "items")
CLIPS = os.path.join(GAMEDATA, "meshes", "anomaly_weapons", "hud_hands_animation")
# The table, its section for the hands and the clips' file.
SETS = [
    ("items_anm_landing_roll.ltx", "item_anm_landing_roll", "landing_roll.omf"),
    ("items_anm_parkour.ltx", "item_anm_parkour", "parkour.omf"),
]
RIG = os.path.join(HERE, "data", "da_hands_rig.json")

FPS = 30
STANDING_EYE = 1.656  # camera_height_factor of the height of the standing body
SHOULDERS = np.array([0.0, -0.2, -0.04])  # the root of the arms before the eye: aside, up, ahead
REACH = 0.985  # of the length of a straight arm
LEG = 0.93  # from the middle of the hips to the ankle
TORSO = 0.72  # from the middle of the hips to the eye

# Of the roll: where the fingers point and where the palm looks, on the ground (aside, height, way) or before the eye (aside, up,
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


# Of the parkour: a palm on the top of the obstacle, and one in the air.
ON_TOP = ((-0.12, 0.05, 1.0), (0.0, -1.0, 0.05), 0.35)
FREE = ((-0.3, 0.42, 0.86), (-0.62, -0.68, 0.32), 0.95)
PALM = 0.04  # the wrist over what the palm lies on
TAKES, LETS_GO = 0.09, 0.07  # seconds the hand turns in


class Motion:
    def __init__(self, name, section):
        self.name = name
        numbers = {}
        for key, line in section.items():
            try:
                numbers[key] = [float(v) for v in line.split(",")]
            except ValueError:
                pass
        self.moments = numbers.pop("moments")
        self.top, self.depth = (numbers.get(k, [0.0])[0] for k in ("top", "depth"))
        self.rolls = name == "landing_roll"
        rows = {k: v for k, v in numbers.items() if len(v) == len(self.moments)}
        if self.rolls:
            rows["eye_height"] = [v * STANDING_EYE for v in rows["eye_height"]]
        self.rows = {k: Keys(self.moments, v) for k, v in rows.items()}
        self.holds = {side: self.find_hold(side) for side in ("left", "right")}

    def __call__(self, row, t, otherwise=0.0):
        return self.rows[row](t) if row in self.rows else otherwise

    def part(self, name, t, aside=0.0):
        return np.array([self(f"{name}_aside", t, aside), self(f"{name}_height", t), self(f"{name}_way", t)])

    def find_hold(self, side):
        """The first and the last moment the hand is on the top."""
        if self.rolls or f"{side}_hand_height" not in self.rows:
            return None
        on = [t for t in np.arange(0, self.moments[-1], 0.01)
              if abs(self.part(f"{side}_hand", t)[1] - self.top - PALM) < 0.02 and self.part(f"{side}_hand", t)[2] > -0.03]
        return (on[0], on[-1]) if on else None

    def held(self, side, t):
        if not self.holds[side]:
            return 0.0
        first, last = self.holds[side]
        share = min((t - first + TAKES) / TAKES, (last + LETS_GO - t) / LETS_GO)
        share = min(max(share, 0.0), 1.0)
        return share * share * (3 - 2 * share)


def read_set(table, hands):
    ini = configparser.ConfigParser(comment_prefixes=(";",), interpolation=None)
    ini.read(os.path.join(TABLES, table), encoding="utf-8")
    return [Motion(name, ini[name]) for key, name in ini[hands].items() if key.startswith("anm_")]


def eye_at(motion, t):
    """-> (place, frame): rows of the frame are the right, the up and the ahead of the eye in (aside, height, way)."""
    turn, bank = math.radians(motion("eye_turn", t)), math.radians(motion("eye_bank", t))
    return motion.part("eye", t), rot_axis((0, 0, 1), -bank) @ rot_axis((1, 0, 0), turn)


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


def turn_of_hand(side, motion, t):
    """-> (where the fingers point, where the palm looks, the bend of the fingers), before the eye."""
    mirror = np.array([-1.0, 1.0, 1.0]) if side == "left" else np.ones(3)
    if not motion.rolls:
        held, (_, R) = motion.held(side, t), eye_at(motion, t)
        (f0, p0, b0), (f1, p1, b1) = FREE, ON_TOP
        fingers = unit(unit(f0) * mirror * (1 - held) + R @ (unit(f1) * mirror) * held)
        return fingers, unit(unit(p0) * mirror * (1 - held) + R @ (unit(p1) * mirror) * held), b0 + (b1 - b0) * held
    keys = TURNS[side]
    k = min(max(sum(1 for key in keys if key[0] <= t) - 1, 0), len(keys) - 2)
    share = min(max((t - keys[k][0]) / (keys[k + 1][0] - keys[k][0]), 0.0), 1.0)
    share = share * share * (3 - 2 * share)

    def seen(key):
        _, space, fingers, palm, bend = key
        fingers, palm = unit(fingers) * mirror, unit(palm) * mirror
        if space == GROUND:
            _, R = eye_at(motion, t)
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

    def turn_of(self, side, fingers, palm):
        """The turn of the hand whose fingers and whose palm look so."""
        m = self.sides[side]
        return self.bind[f"{m['prefix']}_hand"][0] @ m["hand_frame"].T @ frame(fingers, palm)

    def pose(self, targets):
        """targets: {side: (wrist, turn, fingers[, where the elbow is from the wrist[, the shoulder]])} before the eye ->
        {bone: (local R, local T)}, left short by. The fingers are how far they are bent against the rig's own pose, or the
        turn of each joint. A shoulder that is given goes where the arm needs it, so that the elbow is where it is told."""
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

        for side, (wrist, turn, bend, *known) in targets.items():
            m = self.sides[side]
            s, a, b = m["prefix"], m["upper"], m["lower"]
            out = 1.0 if side == "right" else -1.0
            # The shoulder goes along with an arm that reaches far.
            clavicle = f"{s}_clavicle"
            if len(known) == 2:
                elbow = wrist + unit(known[0]) * b
                moved = elbow + unit(known[1] - elbow) * a - world[f"{s}_upperarm"][1]
                Rc, Pc = world[clavicle]
                world[clavicle] = Rc, Pc + moved
                Rp, Pp = world[self.by_name[clavicle]["parent"]]
                local[clavicle] = local[clavicle][0], (Pc + moved - Pp) @ Rp.T
                world[f"{s}_upperarm"] = world[f"{s}_upperarm"][0], world[f"{s}_upperarm"][1] + moved
            shoulder = world[f"{s}_upperarm"][1]
            far = np.linalg.norm(wrist - shoulder) - (a + b) * 0.9
            if far > 0 and len(known) < 2:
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
            pole = known[0] + way if known else np.array([0.75 * out, -0.65, -0.15])
            pole = unit(pole - (pole @ along) * along)
            x = (a * a + reach * reach - b * b) / (2 * reach)
            elbow = shoulder + along * x + pole * math.sqrt(max(a * a - x * x, 0.0))
            hand = shoulder + along * reach
            put(f"{s}_upperarm", self.bind[f"{s}_upperarm"][0] @ m["upper_frame"].T @ frame(elbow - shoulder, hand - elbow))
            put(f"{s}_forearm", self.bind[f"{s}_forearm"][0] @ m["lower_frame"].T @ frame(hand - elbow, shoulder - elbow))
            put(f"{s}_hand", turn)
            # Half of what the wrist is turned about the forearm by lies in the skin of the forearm.
            axis = np.array([1.0, 0.0, 0.0])
            turned = wrap(twist(local[f"{s}_hand"][0], axis) - twist(self.by_name[f"{s}_hand"]["bind_R"], axis))
            R, T = local[f"{s}_forearm_twist"]
            local[f"{s}_forearm_twist"] = (R @ rot_axis(axis, turned * 0.5), T)
            for name in m["fingers"]:
                R, T = self.by_name[name]["bind_R"], self.by_name[name]["bind_T"]
                if isinstance(bend, dict):
                    local[name] = (bend[name], T)
                    continue
                # The turn of a joint is the shortest one that takes the bone above on to this one, and a twist.
                swing = np.cross((1.0, 0.0, 0.0), R[0])
                size = np.linalg.norm(swing)
                if size < 1e-6:
                    continue
                angle = math.atan2(size, R[0][0])
                share = bend if "finger0" not in name else 0.5 + 0.5 * bend
                local[name] = (R @ rot_axis(swing / size, angle * (share - 1.0)), T)
        return local, short


def make(rig, motion, faults):
    arms = Arms(rig)
    frames = int(round(motion.moments[-1] * FPS)) + 1
    Q = {b["name"]: np.zeros((frames, 4)) for b in rig}
    T = {b["name"]: np.zeros((frames, 3)) for b in rig}
    for f in range(frames):
        t = f / FPS
        eye, R = eye_at(motion, t)
        targets = {}
        for side in ("left", "right"):
            fingers, palm, bend = turn_of_hand(side, motion, t)
            targets[side] = (R @ (motion.part(f"{side}_hand", t) - eye), arms.turn_of(side, fingers, palm), bend)
        local, short = arms.pose(targets)
        if short > 0.05:
            faults.add(t, "an arm is short", short)
        for name, (Rl, Tl) in local.items():
            q = mat_to_quat(Rl)
            if f and q @ Q[name][f - 1] < 0:
                q = -q
            Q[name][f], T[name][f] = q, Tl
    return frames, {name: (Q[name], T[name]) for name in Q}


def write(rig, path, clips):
    # Each plays once and holds its last pose, as the other clips of these hands do.
    blob = struct.pack("<IHH4fI", 2, 0, 0, 1.0, 0.0, 8.0, 8.0, 0)
    names = [b["name"] for b in rig]
    os.makedirs(os.path.dirname(path), exist_ok=True)
    size = write_omf(path, 4, names, [{"name": motion.name, "blob": blob} for motion, _, _ in clips],
                     [encode_motion(motion.name, frames, [made[n] for n in names]) for motion, frames, made in clips])
    print(f"{os.path.relpath(path)}: {len(clips)} clips, {size} bytes")


class Faults:
    """What is wrong and how much at the worst, once for all the moments it lasts."""

    def __init__(self):
        self.of = {}

    def add(self, t, what, size):
        first, _, worst = self.of.get(what, (t, t, 0.0))
        self.of[what] = (first, t, max(worst, size))

    def tell(self):
        for what, (first, last, worst) in self.of.items():
            print(f"  {first:.2f}-{last:.2f} s: {what} by {worst * 100:.0f} cm")


def check(motion, faults):
    """Legs no longer than they are, a head on its shoulders, nobody inside the obstacle."""
    for t in np.arange(0, motion.moments[-1] + 0.001, 0.02):
        hips, eye = motion.part("hips", t), motion.part("eye", t)
        for side, sign in (("left", -1), ("right", 1)):
            foot = motion.part(f"{side}_foot", t, 0.11 * sign)
            leg = np.linalg.norm(foot - hips - np.array([0.1 * sign, 0, 0]))
            if leg > LEG:
                faults.add(t, f"the {side} leg is short", leg - LEG)
            if not motion.rolls and motion.top and 0 < foot[2] < (motion.depth or 9) and foot[1] < motion.top + 0.06:
                faults.add(t, f"the {side} foot is inside the obstacle", motion.top + 0.1 - foot[1])
        torso = np.linalg.norm(eye - hips)
        if not motion.rolls and abs(torso - TORSO) > 0.16:
            faults.add(t, "the eye is too near the hips" if torso < TORSO else "the eye is too far from the hips",
                       abs(torso - TORSO))


def sheet(path, motion, rig, frames=None, made=None):
    """The body from the side, and under it the view, at each moment and between them."""
    from PIL import Image, ImageDraw

    half = math.tan(math.radians(75) / 2)
    times = np.linspace(0, motion.moments[-1], 12)
    columns, wide, high, tall = 6, 320, 180, 330
    parts = [tall] + ([high] if made else [])
    picture = Image.new("RGB", (columns * wide, 2 * sum(parts)), "white")

    def limb(a, b, length, pole):
        way = b - a
        along = unit(way)
        pole = unit(pole - (pole @ along) * along)
        return a + way / 2 + pole * math.sqrt(max(length ** 2 - (way @ way) / 4, 0))

    def body(t):
        """-> lines of points with their colours."""
        hips, eye = motion.part("hips", t), motion.part("eye", t)
        turn = math.radians(motion("hips_turn", t))
        ahead = np.array([0, -math.sin(turn), math.cos(turn)])
        shoulders = hips + (eye - hips) * 0.72
        lines = [([hips, shoulders, eye], "#303030")]
        for side, sign, leg, arm in (("left", -1, "#8c564b", "#2060c0"), ("right", 1, "#a0a030", "#c02020")):
            foot = motion.part(f"{side}_foot", t, 0.11 * sign)
            hip = hips + np.array([0.1 * sign, 0, 0])
            angle = math.radians(motion(f"{side}_foot_turn", t))
            toe = foot + 0.18 * np.array([0, -math.sin(angle), math.cos(angle)])
            lines.append(([hip, limb(hip, foot, 0.44, ahead), foot, toe], leg))
            if f"{side}_hand_height" in motion.rows:
                hand, shoulder = motion.part(f"{side}_hand", t), shoulders + np.array([0.18 * sign, 0, 0])
                lines.append(([shoulder, limb(shoulder, hand, 0.29, np.array([0.7 * sign, -0.7, -0.3])), hand], arm))
        return lines

    for number, t in enumerate(times):
        left, up = number % columns * wide, number // columns * sum(parts)
        shot = Image.new("RGB", (wide - 2, tall - 2), (244, 244, 240))
        draw = ImageDraw.Draw(shot)
        scale, middle = 88.0, 0.0 if motion.top else motion.part("hips", t)[2]

        def flat(p):
            return (wide / 2 + (p[2] - middle) * scale, tall - 14 - p[1] * scale)

        draw.line([(0, tall - 14), (wide, tall - 14)], fill="#777777")
        if motion.top:
            far = motion.depth or 9
            draw.rectangle([*flat((0, motion.top, 0)), *flat((0, 0, far))], fill="#d8d0c0", outline="#777777")
        for points, color in body(t):
            draw.line([flat(p) for p in points], fill=color, width=4)
        eye, R = eye_at(motion, t)
        draw.line([flat(eye), flat(eye + R[2] * 0.3)], fill="#ff7f0e", width=2)
        draw.text((4, 2), f"{motion.name} {t:.2f}", fill="black")
        picture.paste(shot, (left, up))
        if not made:
            continue

        shot = Image.new("RGB", (wide - 2, high - 2), (244, 244, 240))
        draw = ImageDraw.Draw(shot)

        def seen(point):
            return (wide / 2 + point[0] / point[2] / half * high / 2, high / 2 - point[1] / point[2] / half * high / 2)

        def line(points, color, width):
            for a, b in zip(points, points[1:]):
                steps = [a + (b - a) * s for s in np.linspace(0, 1, 12)]
                for p, q in zip(steps, steps[1:]):
                    if p[2] > 0.03 and q[2] > 0.03:
                        thick = max(int(width / half * high / 2 / min(p[2], q[2])), 1)
                        draw.line([seen(p), seen(q)], fill=color, width=min(thick, 60))

        def on_floor(x, way):
            y = motion.top if motion.top and 0 <= way <= (motion.depth or 9) else 0
            return R @ (np.array([x, y, way]) - eye)

        for way in np.arange(-3, 7, 0.25 if motion.top else 0.5):
            line([on_floor(x, way) for x in np.linspace(-3, 3, 7)], "#bbbbbb", 0)
        for x in np.arange(-3, 3.1, 0.5):
            line([on_floor(x, way) for way in np.linspace(-3, 7, 41)], "#bbbbbb", 0)
        for points, color in body(t)[1:]:
            if color in ("#8c564b", "#a0a030"):
                line([R @ (p - eye) for p in points], color, 0.09)
        W = fk(rig, made, min(int(round(t * FPS)), frames - 1))
        for s, color in (("l", "#2060c0"), ("r", "#c02020")):
            line([W[f"{s}_{n}"][1] for n in ("upperarm", "forearm", "hand")], color, 0.07)
            for i in (1, 2, 3, 4):
                chain = [f"{s}_hand"] + [f"bip01_{s}_finger{i}{j}" for j in ("", "1", "2")]
                line([W[n][1] for n in chain], color, 0.018)
            line([W[n][1] for n in (f"{s}_hand", f"{s}_finger0", f"{s}_finger01", f"{s}_finger02")], "black", 0.02)
        picture.paste(shot, (left, up + tall))
    picture.save(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", help="look at this motion and write nothing")
    parser.add_argument("--sheet", help="the folder for the pictures")
    asked = parser.parse_args()
    rig = load_rig(RIG)
    for table, hands, file in SETS:
        motions = read_set(table, hands)
        if hands == "item_anm_parkour":
            # Those without a clip of the hands are looked at as well.
            ini = configparser.ConfigParser(comment_prefixes=(";",), interpolation=None)
            ini.read(os.path.join(TABLES, table), encoding="utf-8")
            motions += [Motion(name, ini[name]) for name in ini.sections()
                        if "moments" in ini[name] and name not in [m.name for m in motions]]
        clips = []
        for motion in motions:
            if asked.only and motion.name != asked.only:
                continue
            print(motion.name)
            faults = Faults()
            check(motion, faults)
            has_hands = "left_hand_height" in motion.rows
            frames, made = make(rig, motion, faults) if has_hands else (None, None)
            faults.tell()
            if has_hands:
                clips.append((motion, frames, made))
            if asked.sheet:
                sheet(os.path.join(asked.sheet, f"{motion.name}.png"), motion, rig, frames, made)
        if not asked.only:
            write(rig, os.path.join(CLIPS, file), clips)
