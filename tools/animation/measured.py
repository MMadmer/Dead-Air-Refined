"""Poses measured at key moments, and the motion that goes through them.

A motion is a set of channels: a place (metres) or a turn (a quaternion). The channels of one limb share their moments, those
of different limbs do not: a body never moves all of itself at once. Between two moments a channel goes by a monotone cubic,
so it never runs past its keys and rests where it is told to rest."""
import json

import numpy as np
from scipy.interpolate import PchipInterpolator


def continuous(quats):
    """The same turns without a jump to the other sign."""
    quats = np.array(quats, float)
    for i in range(1, len(quats)):
        if quats[i] @ quats[i - 1] < 0:
            quats[i] = -quats[i]
    return quats


def quats_of(turns):
    """n,3,3 with rows as the axes of the bone -> n,4 (x, y, z, w), as pda_hands_da has them."""
    from scipy.spatial.transform import Rotation

    return continuous(Rotation.from_matrix(np.swapaxes(turns, -1, -2)).as_quat())


def turns_of(quats):
    from scipy.spatial.transform import Rotation

    return np.swapaxes(Rotation.from_quat(quats).as_matrix(), -1, -2)


class Limb:
    """The channels that share their moments."""

    def __init__(self, moments, places, turns):
        self.moments, self.places, self.turns = np.array(moments, float), places, turns
        self.curves = {name: PchipInterpolator(self.moments, np.array(v, float), axis=0) for name, v in places.items()}
        self.curves |= {name: PchipInterpolator(self.moments, continuous(v), axis=0) for name, v in turns.items()}

    def at(self, times):
        times = np.clip(times, self.moments[0], self.moments[-1])
        out = {name: self.curves[name](times) for name in self.places}
        for name in self.turns:
            q = self.curves[name](times)
            out[name] = turns_of(q / np.linalg.norm(q, axis=-1, keepdims=True))
        return out


def reduce(times, places, turns, near=0.008, bent=3.0, most=18):
    """The fewest moments through which the measured motion is still the same to `near` metres and `bent` degrees."""
    chosen = [0, len(times) - 1]
    turns = {name: continuous(v) for name, v in turns.items()}
    while len(chosen) < min(most, len(times)):
        keys = sorted(chosen)
        limb = Limb(times[keys], {n: v[keys] for n, v in places.items()}, {n: v[keys] for n, v in turns.items()})
        wrong = np.zeros(len(times))
        for name, v in places.items():
            wrong = np.maximum(wrong, np.linalg.norm(limb.curves[name](times) - v, axis=1) / near)
        for name, v in turns.items():
            q = limb.curves[name](times)
            q /= np.linalg.norm(q, axis=1, keepdims=True)
            wrong = np.maximum(wrong, np.degrees(2 * np.arccos(np.clip(np.abs((q * v).sum(1)), 0, 1))) / bent)
        wrong[keys] = 0
        worst = int(np.argmax(wrong))
        if wrong[worst] <= 1:
            break
        chosen.append(worst)
    keys = sorted(chosen)
    return Limb(times[keys], {n: v[keys] for n, v in places.items()}, {n: v[keys] for n, v in turns.items()})


def write(path, motions):
    """{motion: {"limbs": {limb: Limb}, and whatever else is known of it}} as text: a line a channel."""
    lines = []
    for motion, known in motions.items():
        rows = [f' "{name}": ' + json.dumps(value, separators=(",", ":")) for name, value in known.items() if name != "limbs"]
        limbs = []
        for name, limb in known["limbs"].items():
            part = {"moments": limb.moments.round(3).tolist(),
                    "places": {n: np.round(v, 3).tolist() for n, v in limb.places.items()},
                    "turns": {n: np.round(v, 3).tolist() for n, v in limb.turns.items()}}
            limbs.append(f'  "{name}": ' + json.dumps(part, separators=(",", ":")))
        rows.append(' "limbs": {\n' + ",\n".join(limbs) + "}")
        lines.append(f'"{motion}": {{\n' + ",\n".join(rows) + "\n}")
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write("{\n" + ",\n".join(lines) + "\n}\n")


def read(path):
    with open(path, encoding="utf-8") as file:
        motions = json.load(file)
    for known in motions.values():
        known["limbs"] = {name: Limb(**limb) for name, limb in known["limbs"].items()}
    return motions
