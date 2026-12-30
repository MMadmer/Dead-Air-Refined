"""Measures the paired motions of a reference and brings them over to our two people: writes data/knife_kills_poses.json.

    python tools/animation/knife_kills_measure.py --reference <folder> --meshes <folder>

--reference: a clip of every motion, <measured>.npz, with the bones of the man and of the hands of the one with the knife
({who}_bones, {who}_turns, {who}_places: frames x bones, the rows of a turn are the axes of the bone, x right, y up, z ahead), and
their own skins, skin_man.npz and skin_hands.npz (bones, turns, places, vertices, triangles, links, shares).
--meshes: as for knife_kills.py.

What touches what is read off the reference's own bodies, for only there are the hands where they were made to be. From them a
hand goes over to our man by the places of his skin it is next to: where the palm lies on a cheek there, it lies on the same
place of the cheek here, however the two men differ. Away from him it keeps the way it goes.
"""
import argparse
import math
import multiprocessing
import os

import numpy as np
from scipy.ndimage import gaussian_filter1d
from scipy.spatial import cKDTree

import measured
from bodies import Model
from body_motion_hands import RIG, frame, unit
from knife_kills import HANDLE, HEADING, MAN_MESH, POSES, joint_between, knife_in, normals_of, smooth, yaw
from knife_kills_moves import MOVES
from pda_hands_da import load_rig, rot_axis

RATE = 30
SCALE = 0.875  # of our man against the one of the reference: his legs are so much shorter, and his eye so much lower
# Four bones of the reference's back are three of ours.
OURS_OF = {"bip01_spine1": "bip01_spine", "bip01_spine2": "bip01_spine1", "bip01_spine3": "bip01_spine2"}
BACK = {"bip01_spine1": "bip01_spine2", "bip01_spine2": "bip01_spine3"}
STANDS = {"behind": (0.0, 1.9, -1.0), "front": (0.0, 1.9, 1.0), "left": (-1.0, 1.9, 0.0), "right": (1.0, 1.9, 0.0)}
STANDS_LOW = {"behind": (0.0, 1.8, -0.8), "front": (0.0, 1.8, 1.0), "left": (-0.8, 1.8, 0.0), "right": (0.8, 1.8, 0.0)}
LOOKS_DOWN = 15.0  # degrees, at one who sits
FIST, BLADE = np.array([0.10, 0.0, 0.02]), unit(np.array([0.07, 0.98, 0.17]))  # of the reference's right hand: the handle and the way of the blade
BY_SKIN, BY_ITSELF = 0.08, 0.30  # metres from the skin within which a hand belongs to it, and from which it does not
TOUCHES = 0.045  # metres from the skin: the hand lies on it
CALM = 3.0  # frames: what our man differs by comes and goes slowly, the measured motion itself is left as sharp as it is


def pole_turn(a, b):
    """The shortest turn that takes the one direction to the other."""
    a, b = unit(a), unit(b)
    axis = np.cross(a, b)
    size = np.linalg.norm(axis)
    return np.eye(3) if size < 1e-7 else rot_axis(axis / size, math.atan2(size, a @ b))


class Skin:
    """A skin of the reference on its own bones."""

    def __init__(self, path):
        data = np.load(path)
        self.names, self.triangles, self.shares = [str(n) for n in data["bones"]], data["triangles"], data["shares"]
        self.links, self.vertices = data["links"], data["vertices"]
        turns, places = data["turns"], data["places"]
        self.local = np.einsum("nkj,nkij->nki", self.vertices[:, None] - places[self.links], turns[self.links])
        self.main = np.array(self.names)[self.links[np.arange(len(self.links)), self.shares.argmax(1)]]

    def pose(self, clip, f):
        known = np.array([name in clip for name in self.names])
        turns = np.array([clip[n][0][f] if k else np.eye(3) for n, k in zip(self.names, known)])
        places = np.array([clip[n][1][f] if k else np.zeros(3) for n, k in zip(self.names, known)])
        shares = self.shares * known[self.links]
        posed = np.einsum("nki,nkij->nkj", self.local, turns[self.links]) + places[self.links]
        return (posed * shares[..., None]).sum(1) / np.maximum(shares.sum(1), 1e-6)[:, None]


class OurMan:
    """Our man in the poses of the reference's."""

    def __init__(self, model):
        self.model, self.by_name = model, {b["name"]: b for b in model.bones}
        self.long = lambda a, b: np.linalg.norm(model.bind[a][1] - model.bind[b][1])

    def pose(self, clip, f):
        world, turn, place = {}, lambda b: clip[b][0][f], lambda b: clip[b][1][f] * SCALE

        def put(bone, R):
            Rp, Pp = world[self.by_name[bone]["parent"]]
            world[bone] = R, self.by_name[bone]["bind_T"] @ Rp + Pp

        world["root_stalker"] = np.eye(3), np.zeros(3)
        world["bip01"] = world["bip01_pelvis"] = turn("bip01_pelvis"), place("bip01_pelvis")
        for bone in ("spine", "spine1", "spine2", "neck", "head"):
            put(f"bip01_{bone}", turn(BACK.get(f"bip01_{bone}", f"bip01_{bone}")))
        for s in "lr":
            for bone in ("clavicle", "upperarm", "forearm", "hand"):
                put(f"bip01_{s}_{bone}", turn(f"bip01_{s}_{bone}"))
            for finger in (f"bip01_{s}_finger{n}{j}" for n in "012" for j in ("", "1", "2")):
                if finger in clip and finger in self.by_name:
                    put(finger, turn(finger))
            thigh, calf, foot, toe = (f"bip01_{s}_{n}" for n in ("thigh", "calf", "foot", "toe0"))
            put(thigh, turn(thigh))
            hip, bent = world[thigh][1], place(calf) - (place(thigh) + place(foot)) / 2 + 1e-3 * turn(thigh)[2]
            knee, ankle = joint_between(hip, place(foot), self.long(thigh, calf), self.long(calf, foot), bent)
            put(thigh, turn(thigh) @ pole_turn(turn(thigh)[0], knee - hip))
            put(calf, turn(calf) @ pole_turn(turn(calf)[0], ankle - knee))
            put(foot, turn(foot))
            put(toe, turn(toe))
        return world


class OurHands:
    """The turns of our hands in the poses of the reference's, which have fingers of three bones and a palm of another length."""

    def __init__(self, rig):
        self.by_name, self.bind = {b["name"]: b for b in rig}, {}
        for b in rig:
            Rp, Pp = self.bind.get(b["parent"], (np.eye(3), np.zeros(3)))
            self.bind[b["name"]] = b["bind_R"] @ Rp, b["bind_T"] @ Rp + Pp

    @staticmethod
    def palm(knuckles, wrist, s):
        fingers = np.mean(knuckles, 0) - wrist
        return frame(fingers, np.cross(fingers, knuckles[0] - knuckles[3]) * (1 if s == "r" else -1))

    def root(self, s, number):
        return f"{s}_finger0" if number == "0" else f"bip01_{s}_finger{number}"

    def pose(self, clip, f, s, grip):
        """-> the turn of the hand, the middle of its palm against the wrist, {finger: its turn on the bone it hangs on}"""
        rest, wrist = self.bind[f"{s}_hand"]
        ours = [self.bind[self.root(s, i)][1] for i in "1234"]
        theirs = [clip[f"bip01_{s}_finger{i}"][1][f] for i in "1234"]
        turn = rest @ self.palm(ours, wrist, s).T @ self.palm(theirs, clip[f"bip01_{s}_hand"][1][f], s)
        if s == "r":  # the blade looks where theirs does
            blade = BLADE @ clip["bip01_r_hand"][0][f]
            turn = turn @ pole_turn(knife_in(np.zeros(3), turn, False)[1][2], blade)
            guard, K = knife_in(np.zeros(3), turn, grip)
            middle = guard + HANDLE * K[2]
        else:
            middle = (np.mean(ours, 0) - wrist) @ rest.T @ turn * 0.6
        fingers = {}
        for number in "01234":
            Rp = turn
            for joint, after in (("", "1"), ("1", "2"), ("2", "3")):
                bone = self.by_name[self.root(s, number) + joint]
                R = bone["bind_R"] @ Rp
                ahead = self.by_name[self.root(s, number) + (after if after != "3" else "2")]["bind_T"] @ R
                way = clip[f"bip01_{s}_finger{number}{after}"][1][f] - clip[f"bip01_{s}_finger{number}{joint}"][1][f]
                R = R @ pole_turn(ahead, way)
                fingers[f"finger{number}{joint}"], Rp = R @ Rp.T, R
        return turn, middle, fingers


class Carrying:
    """What takes a place next to the reference's man to the same place next to ours."""

    def __init__(self, skin, model, standing, ours):
        """standing, ours: both skins in one and the same pose"""
        names = np.array([b["name"] for b in model.bones])
        on = names[model.links[np.arange(len(model.links)), model.share.argmax(1)]]
        out_theirs, out_ours = normals_of(standing, skin.triangles), normals_of(ours, model.triangles)
        part = lambda name: ("arm_" + name[6] if any(x in name for x in ("forearm", "hand", "finger", "foretwist")) else
                             "leg_" + name[6] if any(x in name for x in ("thigh", "calf", "foot", "toe")) else "trunk")
        parts_theirs = np.array([part(OURS_OF.get(n, n)) if n.startswith("bip01") else "trunk" for n in skin.main])
        parts_ours = np.array([part(n) if n.startswith("bip01") else "trunk" for n in on])
        self.same = np.zeros(len(standing), int)
        for kind in np.unique(parts_theirs):
            here, there = np.flatnonzero(parts_theirs == kind), np.flatnonzero(parts_ours == kind)
            far, near = cKDTree(ours[there]).query(standing[here], k=24)
            off = far + 0.12 * (1 - np.einsum("nkj,nj->nk", out_ours[there][near], out_theirs[here]))
            self.same[here] = there[near[np.arange(len(here)), off.argmin(1)]]

    def shift(self, theirs, tree, ours, places):
        """-> how the places have to be shifted, and how far each is from the skin; all in our scale"""
        far, near = tree.query(places, k=32)
        share = np.exp(-(((far - far[:, :1]) / 0.05) ** 2))
        share /= share.sum(1, keepdims=True)
        return ((ours[self.same[near]] - theirs[near]) * share[..., None]).sum(1), far[:, 0]


def wound_of(skin, clip, turn, eye, own, blow, grip):
    """The place of the skin the blade stands in: (vertex, how far from the blade it is)"""
    _, first, last = blow
    soft = np.array([not any(x in n for x in ("arm", "twist", "hand", "finger", "thigh", "calf", "foot", "toe", "pelvis")) for n in skin.main])
    helmet = np.array(["head" in n or n.startswith("bn_") for n in skin.main]) & (skin.vertices[:, 1] > 1.985)
    may = np.flatnonzero(soft & ~helmet & (skin.vertices[:, 1] > 1.25))
    miss = np.zeros(len(may))
    for f in np.unique(np.linspace((first + 0.01) * RATE, (last - 0.02) * RATE, 7).round().astype(int)):
        places = skin.pose(clip, f)
        out = normals_of(places, skin.triangles)[may]
        R, P = own["bip01_r_hand"][0][f], own["bip01_r_hand"][1][f]
        blade = BLADE * grip @ R @ turn
        fist = (P + FIST @ R) @ turn + eye + 0.05 * blade
        way = places[may] - fist
        along = np.clip(way @ blade, 0, 0.19)
        miss += (((way - along[:, None] * blade) ** 2).sum(1) + 0.012 * np.maximum(0.45 + out @ blade, 0)) / 7
    return may[miss.argmin()], math.sqrt(miss.min())


def measure(job):
    index, reference, meshes = job
    move = MOVES[index]
    data = np.load(os.path.join(reference, move.measured + ".npz"))
    clips = {who: {str(b): (data[who + "_turns"][:, i], data[who + "_places"][:, i]) for i, b in enumerate(data[who + "_bones"])}
             for who in ("man", "hands")}
    man, hands = clips["man"], clips["hands"]
    skin, skin_hands = (Skin(os.path.join(reference, f"skin_{who}.npz")) for who in ("man", "hands"))
    model = Model(os.path.join(meshes, MAN_MESH))
    ours, arms = OurMan(model), OurHands(load_rig(RIG))
    count, last = len(man["bip01"][1]), min(len(man["bip01"][1]), len(hands["bip01_neck"][1]))
    poses = [ours.pose(man, f) for f in range(count)]
    carrying = Carrying(skin, model, skin.pose(man, 0) * SCALE, model.skin(poses[0]))

    # Where the eye of the reference is before its man, and how it looks.
    look = rot_axis((1, 0, 0), math.radians(LOOKS_DOWN if move.low else 0.0)) @ yaw(-HEADING[move.side])
    eye = np.array((STANDS_LOW if move.low else STANDS)[move.side]) + np.array(move.stands) @ look
    first = skin.pose(man, 0) * SCALE
    of_eye = carrying.shift(first, cKDTree(first), model.skin(poses[0]), (np.array([[0, 1.87, 0]]) if not move.low else man["bip01_neck"][1][:1]) * SCALE)[0][0]

    sides = {}
    for s in "lr":
        bones = np.array(skin_hands.main)
        palm = np.flatnonzero([n.startswith(f"bip01_{s}_") and ("finger" in n or "hand" in n) for n in bones])[::5]
        arm = np.flatnonzero([n.startswith(f"bip01_{s}_") and "fore" in n for n in bones])[::4]
        sides[s] = {"palm": palm, "arm": arm, "wrist": [], "elbow": [], "shoulder": [], "turn": [], "fingers": [], "gap": [], "hand_shift": [], "arm_shift": []}
    for f in range(last):
        theirs, here = skin.pose(man, f) * SCALE, model.skin(poses[f])
        tree, flesh = cKDTree(theirs), (skin_hands.pose(hands, f) @ look + eye) * SCALE
        for s, side in sides.items():
            place = lambda bone: (hands[f"bip01_{s}_{bone}"][1][f] @ look + eye) * SCALE

            def carried(places):
                shift, far = carrying.shift(theirs, tree, here, places)
                share = np.exp(-((np.maximum(far - far.min(), 0) / 0.03) ** 2))
                own = float(1 - smooth((far.min() - BY_SKIN) / (BY_ITSELF - BY_SKIN)))
                return own * (shift * share[:, None]).sum(0) / share.sum() + (1 - own) * of_eye, far.min()

            turn, middle, fingers = arms.pose(hands, f, s, move.reverse)
            turn, middle = turn @ look, middle @ look
            theirs_middle = place("hand") * 0.4 + np.mean([place(f"finger{i}") for i in "1234"], 0) * 0.6 if s == "l" else \
                ((hands["bip01_r_hand"][1][f] + FIST @ hands["bip01_r_hand"][0][f]) @ look + eye) * SCALE
            shift, gap = carried(flesh[side["palm"]])
            for name, value in (("wrist", theirs_middle - middle), ("hand_shift", shift), ("elbow", place("forearm")), ("arm_shift", carried(flesh[side["arm"]])[0]),
                                ("shoulder", place("upperarm") + of_eye), ("turn", turn), ("fingers", fingers), ("gap", gap)):
                side[name].append(value)

    # ---- the channels
    out, moments, q = {}, np.arange(count) / RATE, measured.quats_of
    local = lambda bone: q(np.array([w[bone][0] @ w[ours.by_name[bone]["parent"]][0].T for w in poses]))
    limb = lambda places, turns, **how: measured.reduce(moments, places, turns, **how)
    out["hips"] = limb({"pelvis": np.array([w["bip01_pelvis"][1] for w in poses])}, {"pelvis_turn": q(np.array([w["bip01_pelvis"][0] for w in poses]))}, near=0.002, bent=0.8, most=count)
    out["back"] = limb({}, {b: local("bip01_" + b) for b in ("spine", "spine1", "spine2", "neck", "head")}, bent=0.8, most=count)
    for s in "lr":
        out[f"{s}_leg"] = limb({"ankle": np.array([w[f"bip01_{s}_foot"][1] for w in poses])},
                               {**{b: local(f"bip01_{s}_{b}") for b in ("thigh", "calf", "toe0")}, "foot": q(np.array([w[f"bip01_{s}_foot"][0] for w in poses]))},
                               near=0.002, bent=1, most=count)
        out[f"{s}_arm"] = limb({}, {b: local(f"bip01_{s}_{b}") for b in ("clavicle", "upperarm", "forearm", "hand")}, bent=1, most=count)
        out[f"{s}_fingers"] = limb({}, {f"finger{n}{j}": local(f"bip01_{s}_finger{n}{j}") for n in "012" for j in ("", "1", "2")}, bent=4, most=count)
    moments = np.arange(last) / RATE
    touches = {}
    for s, side in sides.items():
        moved = lambda name, by: np.array(side[name]) + gaussian_filter1d(np.array(side[by]), CALM, axis=0, mode="nearest")
        places = {"wrist": moved("wrist", "hand_shift"), "elbow": moved("elbow", "arm_shift"), "shoulder": np.array(side["shoulder"])}
        out[f"own_{s}_hand"] = measured.reduce(moments, places, {"turn": q(np.array(side["turn"]))}, near=0.002, bent=1, most=last)
        out[f"own_{s}_fingers"] = measured.reduce(moments, {}, {n: q(np.array([x[n] for x in side["fingers"]])) for n in side["fingers"][0]}, bent=3, most=last)
        lies = np.concatenate([[False], np.array(side["gap"]) < TOUCHES, [False]])
        edges = np.flatnonzero(np.diff(lies.astype(int)))
        touches[s] = [[round(float(a) / RATE, 2), round(float(b - 1) / RATE, 2)] for a, b in zip(edges[::2], edges[1::2]) if b - a > 2]

    # ---- the wounds, as a place on a bone of our man
    wounds, told = [], []
    here, names = model.skin(poses[0]), [b["name"] for b in model.bones]
    out_of = normals_of(here, model.triangles)
    for blow in move.blows:
        vertex, miss = wound_of(skin, man, look, eye, hands, blow, -1 if move.reverse else 1)
        there = carrying.same[vertex]
        bone = names[model.links[there][model.share[there].argmax()]]
        R, P = poses[0][bone]
        wounds.append({"bone": bone, "place": ((here[there] - P) @ R.T).round(3).tolist(), "out": (out_of[there] @ R.T).round(3).tolist()})
        told.append(f"{bone[6:]} at {here[there].round(2)}, {100 * miss:.0f} cm from the blade")
    motion = {"eye": (eye * SCALE + of_eye).round(3).tolist(), "touches": touches, "wounds": wounds, "limbs": out}
    return index, motion, f"{move.name[6:]:<18} eye {np.round(motion['eye'], 2)} | {'; '.join(told)} | left {touches['l']} | keys " + " ".join(str(len(v.moments)) for v in out.values())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--reference", required=True)
    parser.add_argument("--meshes", required=True)
    asked = parser.parse_args()
    with multiprocessing.Pool(14) as pool:
        done = pool.map(measure, [(i, asked.reference, asked.meshes) for i in range(len(MOVES))], 1)
    measured.write(POSES, {MOVES[i].name: motion for i, motion, _ in done})
    print("\n".join(line for *_, line in done))
    print(f"{os.path.relpath(POSES)}: {os.path.getsize(POSES) // 1024} KB")
