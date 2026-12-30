"""Makes the paired kills with a knife: how both bodies move, and the clips of the first person hands.

    python tools/animation/knife_kills.py --meshes <folder> [--only knife_behind_throat] [--sheet folder]

The poses of both people and the places the blade goes into are measured ones (data/knife_kills_poses.json, written by
knife_kills_measure.py); knife_kills_moves.py says when the blade is in the man. This tool keeps the hands, the forearms and the
blade out of our man where the measured ones graze him, brings the blade all the way into its wound, moves the view and the body
of the one with the knife, and writes
  configs/items/items/items_anm_knife_kills.ltx   the kills and the rows of the body of the one with the knife
                                                  (docs/dead-air/MODDING.md, "Knife kills"),
  meshes/anomaly_weapons/hud_hands_animation/knife_kills.omf   his hands and the knife before his eye,
  meshes/actors/knife_kills/men.omf   the whole body of the man; the hands take every clip of their own folder, so not there.
It names what is still wrong. --sheet draws every motion with the models of the game: what the eye sees, and both from the side.

--meshes: a folder with the game's stalker_neutral_2_face_2_new.ogf, and for the pictures wpn_hand_01.ogf and wpn_knife_5_hud.ogf.

Places are to the right, up and ahead, in metres. The space of the pair begins on the ground under the man and looks where the
one with the knife looks; the space of the man looks where he looks.
"""
import argparse
import functools
import json
import math
import multiprocessing
import os
import struct

import numpy as np
from scipy.interpolate import PchipInterpolator
from scipy.ndimage import gaussian_filter1d, maximum_filter1d
from scipy.spatial import cKDTree

import body_motion_hands as hands_clips
import measured
from bodies import Model, Picture, looks
from body_motion_hands import CLIPS, FPS, HERE, RIG, TABLES, Arms, Faults, unit
from knife_kills_moves import CUT, MOVES, NECK
from ogf_bones import set_hpb
from pda_hands_da import encode_motion, fk, load_rig, mat_to_quat, rot_axis, write_omf

TABLE = os.path.join(TABLES, "items_anm_knife_kills.ltx")
HANDS_OMF = os.path.join(CLIPS, "knife_kills.omf")
MEN_OMF = os.path.join(os.path.dirname(os.path.dirname(CLIPS)), "actors", "knife_kills", "men.omf")
POSES = os.path.join(HERE, "data", "knife_kills_poses.json")
MAN_MESH, HANDS_MESH, KNIFE_MESH = "stalker_neutral_2_face_2_new.ogf", "wpn_hand_01.ogf", "wpn_knife_5_hud.ogf"

GRIP = json.load(open(os.path.join(HERE, "data", "da_knife_grip.json")))
GUN_R = np.array(GRIP["gun_in_hand"]["R"]).reshape(3, 3)
GUN_T = np.array(GRIP["gun_in_hand"]["T"])
FINGERS = {name: np.array(R).reshape(3, 3) for name, R in GRIP["fingers"].items()}
IN_GUN = set_hpb(math.radians(10), 0, 0)  # item_orientation of the knives
TURNED_OVER = np.diag((-1.0, 1.0, -1.0))

TIP = 0.171  # of the blade of the shortest knife, from its guard
HANDLE = -0.040  # the middle of the handle, that lies in the palm, from there too
EYE = 1.656
NEAREST = 0.50  # between the two on the ground: who comes nearer bends over
HEADING = {"behind": 0.0, "front": 180.0, "left": -90.0, "right": 90.0}  # where the man looks
SIDES = {"left": "l", "right": "r"}
LOW_LOOK = 15.0  # degrees down, at one who sits
FACE = 0.12  # from the eye to anything of the man at the least: many wear a hood
CLEAR, CLEAR_OF_BLADE = 0.08, 0.10  # from the eye to his own hands and forearms, and to the blade
LEAST_IN = 0.06  # of the blade that goes in
IN_FLESH = 0.025  # metres under the skin it is at the least till it leaves him
ENTERS_IN, LEAVES_IN = 0.10, 0.14  # seconds in which a blade comes to its wound and leaves it
COMES_IN = 0.22  # seconds at the least in which the eye comes to its place
COMES = 0.34  # seconds at the least in which the hands return from the man to the eye
STIFF = 60.0  # of the way the hands are led aside by where they were measured
GRAZE = 0.012  # metres a hand may be in the skin: where it holds him it presses, and clothes give way
AT_EASE = 300.0  # how much slower the elbow of an arm changes its side that is bent by BENT more than the measured one
BENT = 0.06  # metres the elbow is off the straight line at which its plane is sure
REACHES = 0.997  # of its length an arm is stretched to at the most
ALONG_ARM = (0.15, 0.35, 0.55, 0.75, 0.95)  # the places of the forearm that are kept out of him, from the wrist to the elbow
ARM_THICK = (0.028, 0.034, 0.038, 0.042, 0.044)
VIEW = math.tan(math.radians(75) / 2)  # half the height of what is seen, a metre ahead, with a wide field of view
WIDE = 16 / 9
LEANS = 0.5  # of the way the eye gives way to him the shoulders go as well
SLEEVE_ENDS = 0.62  # of the way from the elbow to the shoulder: there the shortest sleeve of an outfit ends, and one looks into it
DOWN_RATHER = 0.10  # metres the way of a sleeve out of the view may be longer when it goes down
SLEEVE = 0.10  # metres from the bone to its cloth
BY_THE_EYE = 0.14  # metres from the eye at which an upper arm goes by it: nearer the eye is in the sleeve
JAW = 1.67, 0.35  # his jaw goes up from the chin to the ears: its height in the middle and the slope; no blade goes in above
JERK = 0.03  # metres a frame squared that ours may have over the measured
SPIN = 0.03  # square metres that a hand turned by a radian is as bad as
ENTERS_BY = 0.2  # of the blade that may go along with the skin, not against it, where it enters
AS_NEAR = 0.02  # metres: such a difference between two places for a wound is none
WOUND = 0.015  # metres the blade may go into him beside the wound
DEEPEST = 0.12
OF_THE_NECK = 0.12, 0.24  # metres from the line of the neck: up to the one a wound is of an artery, from the other on of the trunk
TRUNK_BLEEDS = 0.4  # of what an artery gives
SKIN_APART = 0.022  # metres between the places on his skin that say what is in him
MEN_STAND_AFTER = 0.5  # seconds his motion goes on after he is let go of


def smooth(s):
    s = np.clip(s, 0.0, 1.0)
    return s * s * (3 - 2 * s)


def yaw(angle):
    return rot_axis((0.0, 1.0, 0.0), math.radians(angle))


def arc(a, b, most=math.pi):
    """The shortest turn that takes the one direction to the other, or as far as it may."""
    a, b = unit(a), unit(b)
    axis = np.cross(a, b)
    size = np.linalg.norm(axis)
    return np.eye(3) if size < 1e-7 else rot_axis(axis / size, min(math.atan2(size, a @ b), most))


def share_of(turn, share):
    """Of a turn."""
    from scipy.spatial.transform import Rotation

    return Rotation.from_rotvec(Rotation.from_matrix(turn).as_rotvec() * share).as_matrix()


def joint_between(a, b, upper, lower, pole):
    """-> the joint and the end of a limb of two bones that goes from the one place to the other, bent towards the pole"""
    way = b - a
    length = np.linalg.norm(way)
    along = way / length
    length = min(length, (upper + lower) * 0.9995)
    x = (upper * upper + length * length - lower * lower) / (2 * length)
    pole = unit(pole - (pole @ along) * along)
    return a + along * x + pole * math.sqrt(max(upper * upper - x * x, 0.0)), a + along * length


def settle(count, wants, stiff=16.0, home=0.002, rounds=16, most=0.05, turns=0.0):
    """The smoothest way aside, count frames of it, on which everything wanted holds as well as it can. wants(aside) ->
    [(frame, direction, how far to go along it, weight)] from where the way is by now. With `turns`, the square of the metres
    that a radian is as bad as, it is wants(aside, spin), every want has the place it is about against the middle of the turn
    as well, and -> the way aside, the turns."""
    size = 6 if turns else 3
    worth = np.diag([1.0] * 3 + [turns] * (size - 3))
    aside = np.zeros((count, size))
    second = np.diff(np.eye(count), 2, axis=0)
    calm = np.kron(stiff * second.T @ second + home * np.eye(count), worth)
    for _ in range(rounds):
        A, b = calm.copy(), -(calm @ aside.reshape(-1))
        for frame, way, far, weight, *lever in (wants(aside[:, :3], aside[:, 3:]) if turns else wants(aside)):
            at = slice(frame * size, frame * size + size)
            way = np.concatenate([way, np.cross(lever[0], way)]) if turns else way
            A[at, at] += weight * np.outer(way, way)
            b[at] += weight * far * way
        step = np.linalg.solve(A, b).reshape(count, size)
        longest = np.linalg.norm(step[:, :3], axis=1).max() + 0.1 * np.linalg.norm(step[:, 3:], axis=1).max()
        aside = aside + step * min(1.0, most / max(longest, 1e-9))
        if longest < 0.0015:
            break
    return (aside[:, :3], aside[:, 3:]) if turns else aside


def spun(turns, spins):
    """Each turn turned by a rotation vector of the world."""
    return np.array([turn @ rot_axis(unit(spin), np.linalg.norm(spin)) if np.linalg.norm(spin) > 1e-9 else turn for turn, spin in zip(turns, spins)])


def unit_rows(v):
    return v / (np.linalg.norm(v, axis=-1, keepdims=True) + 1e-12)


def normals_of(places, faces):
    n = np.cross(places[faces[:, 1]] - places[faces[:, 0]], places[faces[:, 2]] - places[faces[:, 0]])
    out = np.zeros_like(places)
    for i in range(3):
        np.add.at(out, faces[:, i], n)
    out /= np.linalg.norm(out, axis=1, keepdims=True) + 1e-12
    return out if ((places - places.mean(0)) * out).sum() > 0 else -out


def strewn(places, faces, apart):
    """-> the face and the shares of its corners of places all over a surface, no farther from one another than that"""
    of, shares = [], []
    longest = np.linalg.norm(places[faces] - places[np.roll(faces, 1, axis=1)], axis=2).max(1)
    for n in np.unique(cuts := np.ceil(longest / apart).astype(int)):
        if n:
            grid = np.array([(i, j, n - 1 - i - j) for i in range(n) for j in range(n - i)], float)
            these = np.flatnonzero(cuts == n)
            of.append(np.repeat(these, len(grid)))
            shares.append(np.tile((grid + 1 / 3) / n, (len(these), 1)))
    return np.concatenate(of), np.concatenate(shares)


def windings(points, places, faces):
    """-> how many times a surface goes round each point: 1 in it, 0 out of it"""
    found = []
    for some in np.array_split(points, max(len(points) // 200, 1)):
        a, b, c = (places[faces[:, i]][None] - some[:, None] for i in range(3))
        la, lb, lc = (np.linalg.norm(v, axis=2) for v in (a, b, c))
        solid = np.arctan2((a * np.cross(b, c)).sum(2), la * lb * lc + (a * b).sum(2) * lc + (b * c).sum(2) * la + (c * a).sum(2) * lb)
        found.append(np.abs(solid.sum(1)) / (2 * math.pi))
    return np.concatenate(found)


@functools.lru_cache(None)
def the_man(path):
    """The model, and `outer`: 1 at every face that is his skin and looks out, -1 where it is turned in, 0 at what lies within
    him and at what has no inside, such as hair."""
    model = Model(path)
    corners = model.places[model.triangles].astype(np.float32)
    ways = unit_rows(np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]))
    before, behind = (windings(corners.mean(1) + ways * side, model.places.astype(np.float32), model.triangles) > 0.5 for side in (0.006, -0.006))
    model.outer = behind.astype(int) - before.astype(int)
    return model


class Man:
    """The one who is killed: his pose at any moment, his skin, and what touches it."""

    def __init__(self, model, known, side, low):
        self.model, self.poses, self.wounds, self.low = model, known["limbs"], [], low
        self.by_name = {b["name"]: b for b in model.bones}
        self.faces = yaw(HEADING[side])
        self.legs = {}
        for s in "lr":
            hip, knee, ankle = (model.bind[f"bip01_{s}_{n}"][1] for n in ("thigh", "calf", "foot"))
            self.legs[s] = np.linalg.norm(knee - hip), np.linalg.norm(ankle - knee)
        self.known = {}
        self.strewn, self.shares = strewn(model.places, model.triangles, SKIN_APART)
        skin = model.outer[self.strewn] != 0
        self.strewn, self.shares = self.strewn[skin], self.shares[skin]
        on = np.array(model.names)[model.links[np.arange(len(model.links)), model.share.argmax(1)]]
        on = on[model.triangles[self.strewn][np.arange(len(self.strewn)), self.shares.argmax(1)]]
        spots = (model.places[model.triangles[self.strewn]] * self.shares[..., None]).sum(1)
        trunk = np.isin(on, [f"bip01_{b}" for b in ("spine", "spine1", "spine2", "neck", "head", "l_clavicle", "r_clavicle")])
        soft = trunk & (spots[:, 1] < JAW[0] - JAW[1] * np.maximum(spots[:, 2], -0.05)) & (np.abs(spots[:, 0]) < 0.20)
        self.soft = np.flatnonzero(soft)
        self.neck = np.flatnonzero(soft & (self.off_neck(spots, model.bind)[0] < OF_THE_NECK[0]))

    def own(self, t):
        """{bone: (R, P)} in his own space."""
        g = {name: limb.at(np.array([t])) for name, limb in self.poses.items() if not name.startswith("own")}
        if self.low:  # his hips are where he sits, whatever befalls him
            g["hips"]["pelvis"] = self.poses["hips"].at(np.array([0.0]))["pelvis"]
        hips = g["hips"]["pelvis_turn"][0], g["hips"]["pelvis"][0]
        world = {"root_stalker": (np.eye(3), np.zeros(3)), "bip01": hips, "bip01_pelvis": hips}

        def put(bone, R):
            Rp, Pp = world[self.by_name[bone]["parent"]]
            world[bone] = R @ Rp, self.by_name[bone]["bind_T"] @ Rp + Pp

        for bone in ("spine", "spine1", "spine2", "neck", "head"):
            put(f"bip01_{bone}", g["back"][bone][0])
        for s in "lr":
            for bone in ("clavicle", "upperarm", "forearm", "hand"):
                put(f"bip01_{s}_{bone}", g[f"{s}_arm"][bone][0])
            for finger, turns in g[f"{s}_fingers"].items():
                put(f"bip01_{s}_{finger}", turns[0])
            leg = g[f"{s}_leg"]
            thigh, calf, foot, toe = (f"bip01_{s}_{n}" for n in ("thigh", "calf", "foot", "toe0"))
            put(thigh, leg["thigh"][0])
            put(calf, leg["calf"][0])
            (R, hip), (Rc, knee) = world[thigh], world[calf]
            ankle = self.by_name[foot]["bind_T"] @ Rc + knee
            # The feet stand where they were measured, however the keys of the hips and the legs differ.
            bent, stands = joint_between(hip, leg["ankle"][0], *self.legs[s], knee - (hip + ankle) / 2 + 1e-4 * R[2])
            world[thigh] = R @ arc(knee - hip, bent - hip), hip
            world[calf] = Rc @ arc(ankle - knee, stands - bent), bent
            world[foot] = leg["foot"][0], stands
            world[toe] = leg["toe0"][0] @ leg["foot"][0], self.by_name[toe]["bind_T"] @ leg["foot"][0] + stands
        return world

    def bones(self, t):
        """In the space of the pair."""
        key = round(t, 4)
        if key not in self.known:
            self.known[key] = {bone: (R @ self.faces, P @ self.faces) for bone, (R, P) in self.own(t).items()}
        return self.known[key]

    def skin(self, t):
        key = "skin", round(t, 4)
        if key not in self.known:
            places = self.model.skin(self.bones(t))
            normals = normals_of(places, self.model.triangles)
            corners = self.model.triangles[self.strewn]
            spots = (places[corners] * self.shares[..., None]).sum(1)
            flat = unit_rows(np.cross(places[corners[:, 1]] - places[corners[:, 0]], places[corners[:, 2]] - places[corners[:, 0]]))
            flat *= self.model.outer[self.strewn][:, None]
            self.known[key] = places, normals, spots, flat, cKDTree(spots)
        return self.known[key]

    def outside(self, points, t):
        """-> how far each point is out of him, below zero when it is in him; and the way out"""
        _, _, spots, flat, tree = self.skin(t)
        far, near = tree.query(points, k=6)
        share = 1 / (far + 1e-3) ** 2
        share /= share.sum(1, keepdims=True)
        out = (flat[near] * share[..., None]).sum(1)
        out /= np.linalg.norm(out, axis=1, keepdims=True) + 1e-9
        away = points - (spots[near] * share[..., None]).sum(1)
        # Nobody is so thick that a hand gets deeper into him.
        depth = np.where(((away * out).sum(1) < 0) & (far[:, 0] < DEEPEST), -far[:, 0], far[:, 0])
        # Out of him the way out is from the nearest of the skin, what lies on it goes along its normal.
        off = (points - spots[near[:, 0]]) * np.sign(depth)[:, None]
        clear = np.abs(depth) > 0.012
        return depth, np.where(clear[:, None], off / (np.abs(depth) + 1e-9)[:, None], out)

    def wound(self, number, t):
        """-> the place on his skin the blade goes into, and what looks out of him there"""
        _, _, spots, flat, _ = self.skin(t)
        return spots[self.wounds[number]], flat[self.wounds[number]]

    @staticmethod
    def off_neck(places, bones):
        """-> how far they are from the line of the neck, and where along it: 0 at its root, 1 at the skull"""
        neck, head = bones["bip01_neck"][1], bones["bip01_head"][1]
        up = np.clip((places - neck) @ (head - neck) / ((head - neck) @ (head - neck)), -0.4, 1.6)
        return np.linalg.norm(places - neck - np.multiply.outer(up, head - neck), axis=-1), up

    def bone_at(self, place, t):
        spot = self.skin(t)[4].query(place)[1]
        nearest = self.model.triangles[self.strewn[spot]][self.shares[spot].argmax()]
        bone = self.model.names[self.model.links[nearest][self.model.share[nearest].argmax()]]
        while bone not in self.bones(t):  # those of a face differ from head to head
            bone = self.by_name[bone]["parent"]
        return bone


class Own:
    """The hands of the one with the knife as they were measured, in the space of the pair."""

    def __init__(self, known, rig, faces):
        self.poses, self.touches, self.faces = known["limbs"], known["touches"], faces
        self.eye = np.array(known["eye"]) @ faces
        self.by_name = {b["name"]: b for b in rig}
        self.last = min(self.poses[f"own_{s}_hand"].moments[-1] for s in "lr")

    def hand(self, s, t):
        """-> the wrist, the turn of the hand, the elbow, the shoulder"""
        at = self.poses[f"own_{s}_hand"].at(np.array([min(t, self.last)]))
        return tuple(at[name][0] @ self.faces for name in ("wrist", "turn", "elbow", "shoulder"))

    def fingers(self, s, t):
        """{bone: the turn on the bone it hangs on}"""
        at = self.poses[f"own_{s}_fingers"].at(np.array([min(t, self.last)]))
        name = lambda finger: f"{s}_{finger}" if finger[6] == "0" else f"bip01_{s}_{finger}"
        return {name(finger): turns[0] for finger, turns in at.items()}

    def flesh(self, s, turn, fingers):
        """-> the places in the palm and in the fingers against the wrist, and how thick the hand is there"""
        places, thick, tips = [], [], []
        for number in "01234":
            root = f"{s}_finger0" if number == "0" else f"bip01_{s}_finger{number}"
            R, P = turn, np.zeros(3)
            for joint in ("", "1", "2"):
                bone = self.by_name[root + joint]
                P = bone["bind_T"] @ R + P
                R = fingers[root + joint] @ R
                places.append(P)
                thick.append(0.013 if joint else 0.017)
            tips.append(P + self.by_name[root + "2"]["bind_T"] @ R * 0.8)
        knuckles = np.array([places[i] for i in (3, 6, 9, 12)])
        places += tips + [knuckles.mean(0) * 0.45, knuckles.mean(0) * 0.8, np.zeros(3)]
        return np.array(places), np.array(thick + [0.010] * 5 + [0.021, 0.021, 0.026])


def knife_in(wrist, turn, reverse):
    """-> the guard and the turn of the knife in that hand"""
    K = IN_GUN @ GUN_R @ turn
    guard = wrist + GUN_T @ turn
    # Turned over, the handle lies in the palm as before: it is the blade that goes to the other side of the fist.
    return (guard - 2 * HANDLE * (TURNED_OVER @ K)[2], TURNED_OVER @ K) if reverse else (guard, K)


class Scene:
    """Both people of one motion at every frame of its clip."""

    def __init__(self, rig, model, move):
        known = measured.read(POSES)[move.name]
        self.rig, self.move, self.arms = rig, move, Arms(rig)
        self.man = Man(model, known, move.side, move.low)
        self.own = Own(known, rig, self.man.faces)
        self.times = np.arange(int(round(move.ends * FPS)) + 1) / FPS
        self.enters = [first for _, first, _ in move.blows]
        self.fingers = [self.own.fingers("l", t) for t in self.times]
        self.apart = max(-self.own.eye[2], NEAREST)
        self.moments = self.moments_of()
        self.make_eye()
        self.make_hands()

    def moments_of(self):
        """Those of the table: evenly, and every blow."""
        move, last = self.move, float(self.times[-1])
        blows = {round(t, 2) for t in self.enters}
        moments = sorted({round(float(t), 2) for t in np.linspace(0, last, max(int(round(move.ends / 0.11)), 8) + 1)} | blows)
        moments = [t for i, t in enumerate(moments) if not i or t in blows or t - moments[i - 1] > 0.035]
        return moments[:-1] + [round(last, 2)]

    # ---- the view

    def make_eye(self):
        """The view of the measured motion stands still, and so does this one: it only comes to its place, gives a little with every
        blow, and returns."""
        move, times, seat = self.move, self.times, self.own.eye
        go, end = move.lets_go, times[-1]
        begins = [first - ENTERS_IN for first in self.enters] + [first for s in "lr" for first, _ in self.own.touches[s]]
        self.comes_by = min(max(min(begins), COMES_IN), min(self.enters) - ENTERS_IN)
        comes, back = smooth(times / self.comes_by), smooth((times - go) / max(end - go, 0.01))
        there = comes * (1 - back)
        # He comes up from where the arms of a man who fights do not reach him.
        start = np.array([seat[0] * 0.3, EYE, min(seat[2] - 0.05, -NEAREST - (0.12 if move.state == "alert" and move.side != "behind" else 0.0))])
        place = start + (seat - start) * there[:, None]
        bank, nod = np.zeros(len(times)), np.zeros(len(times))
        for at in self.enters:
            struck = np.exp(-((times - at - 0.05) / 0.09) ** 2)
            place[:, 2] += 0.012 * struck
            place[:, 1] -= 0.006 * struck
            bank += 1.0 * struck
            nod += 0.8 * struck

        # Nothing of the man comes into his face.
        def wants(aside):
            for f in np.flatnonzero(times <= go):
                gap, out = self.man.outside(place[f:f + 1] + aside[f], times[f])
                if gap[0] < FACE:
                    yield f, out[0], FACE - gap[0], 0.5

        # The game has the view at the moments of the table and goes between them as this does: the hands are made for that one.
        played = lambda values: PchipInterpolator(self.moments, np.stack([np.interp(self.moments, times, v) for v in np.atleast_2d(values)], 1))(times)
        self.eye_place = played((place + settle(len(times), wants, stiff=200.0, rounds=6)).T)
        self.eye_turn, self.eye_bank = played([(LOW_LOOK if move.low else 0.0) * there + nod, bank]).T
        self.eye_frame = [rot_axis((0, 0, 1), -math.radians(b)) @ rot_axis((1, 0, 0), math.radians(a)) for a, b in zip(self.eye_turn, self.eye_bank)]

    # ---- the hands

    def stays(self):
        """How far the hands belong to the man at every moment, and not to the eye: from the first time one of them touches him
        to the last."""
        acts = [act for s in "lr" for act in self.own.touches[s]] + [(first, last) for _, first, last in self.move.blows]
        last = min(max(last for _, last in acts), self.move.lets_go)
        return smooth(self.times / self.comes_by) * (1 - smooth((self.times - last) / max(self.times[-1] - last, COMES)))

    def make_hands(self):
        """The hands and the arms are where they were measured, frame by frame. The eye is nearly there as well: what it is
        away by while it comes and goes is taken over by the hands while they do not touch him."""
        count, stays = len(self.times), self.stays()
        self.wrists, self.turns, self.elbows, self.shoulders = {}, {}, {}, {}
        look = rot_axis((1, 0, 0), math.radians(LOW_LOOK if self.move.low else 0.0))
        for side, s in SIDES.items():
            wrists, turns, elbows, shoulders = np.zeros((count, 3)), np.zeros((count, 3, 3)), np.zeros((count, 3)), np.zeros((count, 3))
            for f, t in enumerate(self.times):
                wrist, turn, elbow, shoulder = self.own.hand(s, t)
                R = share_of(look.T @ self.eye_frame[f], 1.0 - stays[f])
                stands = self.own.eye + (self.eye_place[f] - self.own.eye) * (1.0 - stays[f])
                wrists[f], turns[f] = (wrist - self.own.eye) @ R + stands, turn @ R
                leans = (self.eye_place[f] - self.own.eye) * stays[f] * LEANS
                elbows[f], shoulders[f] = (elbow - wrist) @ R + leans * 0.5, (shoulder - wrist) @ R + leans
            self.turns[side] = turns
            self.make_arm(side, wrists, elbows, shoulders)
            if side == "right":
                self.man.wounds = [self.find_wound(*blow, wrists) for blow in self.move.blows]
            aside, spin = settle(count, lambda aside, spin: self.wanted(side, wrists + aside, spun(turns, spin)), stiff=STIFF, home=self.move.keeps, turns=SPIN)
            self.wrists[side], self.turns[side] = wrists + aside, spun(turns, spin)
            self.make_arm(side, self.wrists[side], elbows, shoulders)

    def way_in(self, how, place, guard, way):
        """What brings the blade into that place: aside, and so far along that he has at least its end and at most the whole of it."""
        along = ((place - guard) @ way)[..., None]
        off = place - guard - way * along
        if how == CUT:
            return off + way * (np.minimum(along - 0.02, 0.0) + np.maximum(along - TIP, 0.0))
        return off + way * (np.minimum(along - 0.004, 0.0) + np.maximum(along - (TIP - LEAST_IN), 0.0))

    def find_wound(self, how, first, last, wrists):
        """The place the measured blade is nearest to, all the while it is in him, and where the hand is not in him then."""
        frames = np.unique(np.linspace(first * FPS + 1, min(last, first + self.move.holds) * FPS - 1, 5).round().astype(int)) if how != CUT else [int(round((first + last) / 2 * FPS))]
        soft, ways, worth, miss, leaves = self.man.neck if how == NECK else self.man.soft, [], 0.0, 0.0, 0.0
        for f in frames:
            _, _, places, normals, _ = self.man.skin(self.times[f])
            guard, K = knife_in(wrists[f], self.turns["right"][f], self.move.reverse)
            ways.append(self.way_in(how, places[soft], guard, K[2]))
            facing = np.abs(normals[soft] @ K[2]) if how == CUT else np.maximum(0.5 + normals[soft] @ K[2], 0)
            worth = worth + ((ways[-1] ** 2).sum(1) + 0.02 * facing) / len(frames)
            miss = miss + np.linalg.norm(ways[-1], axis=1) / len(frames)
            leaves = leaves + normals[soft] @ K[2] / len(frames)
        # A place on the other side of the neck may suit the hand better, but there the blade never was, or has come out of it.
        miss = miss + (leaves > ENTERS_BY)
        best = np.flatnonzero(miss < miss.min() + AS_NEAR) if how == NECK else np.argsort(worth)[:250]
        for i, f in enumerate(frames):
            flesh, thick = self.flesh("right", f, wrists[f])
            gap = self.man.outside((flesh + ways[i][best][:, None]).reshape(-1, 3), self.times[f])[0].reshape(len(best), -1) - thick
            worth[best] += 25 * (np.minimum(gap + 0.004, 0) ** 2).max(1) / len(frames)
        return int(soft[best[worth[best].argmin()]])

    def blade_wanted(self, number, how, first, last, t, guard, way):
        """-> [(direction, how far along it, weight)] that bring the blade to its wound"""
        place, out = self.man.wound(number, t)
        # It goes in at the wound. How it goes on, twisted or torn out as he turns, is the measured hand's.
        there = smooth((t - first + ENTERS_IN) / ENTERS_IN) * (1 - smooth((t - last) / LEAVES_IN)) * (1 - 0.93 * smooth((t - first - self.move.holds) / self.move.holds))
        along = float((place - guard) @ way)
        off = place - guard - way * along
        if how == CUT:  # drawn along him: only so deep as the skin, and through the wound itself in the middle
            off = place - guard - way * min(max(along, 0.02), TIP)
            middle = math.exp(-((t - (first + last) / 2) / 0.03) ** 2)
            return [(out, off @ out - 0.012, 4.0 * there), (unit(off - (off @ out) * out), np.linalg.norm(off - (off @ out) * out), 2.0 * middle)]
        aside = unit(np.cross(way, (0.3, 0.9, 0.1)))
        up = np.cross(way, aside)
        # From the guard at the skin to a blade that is in him by its least. Where exactly it goes in matters less than that.
        deep = min(along - 0.004, 0.0) + max(along - (TIP - LEAST_IN), 0.0)
        off = off * max(1.0 - WOUND / max(np.linalg.norm(off), 1e-9), 0.0)
        return [(aside, off @ aside, 4.0 * there), (up, off @ up, 4.0 * there), (way, deep, 3.0 * there)]

    def wanted(self, side, wrists, turns):
        """What settle() has to bring about for a hand: the blade in the wound, the palm on the skin, and nothing of the hand,
        the forearm or the blade in the man."""
        eye_at, lies = self.eye_place, self.own.touches[SIDES[side]]
        for f, t in enumerate(self.times):
            in_wound = False
            places, thick = self.flesh(side, f, wrists[f], turns[f])
            palms = len(places) - len(ALONG_ARM)
            if side == "right":
                guard, K = knife_in(wrists[f], turns[f], self.move.reverse)
                for number, (how, first, last) in enumerate(self.move.blows):
                    if first - ENTERS_IN <= t <= last + LEAVES_IN:
                        in_wound = True
                        for way, far, weight in self.blade_wanted(number, how, first, last, t, guard, K[2]):
                            place = self.man.wound(number, t)[0]
                            yield f, way, far, weight, guard + K[2] * min(max((place - guard) @ K[2], 0.0), TIP) - wrists[f]
                        # Whatever it does in him, it does not leave him before its time.
                        if first <= t <= last:
                            gap = self.man.outside(blade := self.blade(wrists[f], turns[f]), t)[0]
                            if gap.min() > -IN_FLESH:
                                # Back to its wound: the flesh that is the nearest may be another, his face before the throat.
                                place, faces = self.man.wound(number, t)
                                i = int(np.linalg.norm(blade - place, axis=1).argmin())
                                way = place - faces * IN_FLESH - blade[i]
                                yield f, unit(way), min(np.linalg.norm(way), 0.05), 12.0, blade[i] - wrists[f]
                if not in_wound:
                    blade = self.blade(wrists[f], turns[f])
                    places, thick = np.vstack([places, blade]), np.concatenate([thick, np.full(len(blade), 0.004)])
            gap, out = self.man.outside(places, t)
            gap = gap - thick
            for i in np.argsort(gap)[:5]:
                if gap[i] < -GRAZE:
                    if self.move.around:
                        out[i] = unit(out[i] + unit(eye_at[f] - places[i]) * min(max(-gap[i] - 0.03, 0.0) / 0.02, 3.0))
                    yield f, out[i], min(-GRAZE - gap[i], 0.06), 3.0, places[i] - wrists[f]
            if side == "left" and any(first <= t <= last for first, last in lies):
                i = int(np.argmin(gap[:palms]))
                if gap[i] > 0.004:
                    yield f, -out[i], min(gap[i] - 0.004, 0.05), 1.0, places[i] - wrists[f]
            for near, clear in [(places[:palms + len(ALONG_ARM)] - eye_at[f], CLEAR)] + ([(self.blade(wrists[f], turns[f]) - eye_at[f], CLEAR_OF_BLADE)] if side == "right" else []):
                far = np.linalg.norm(near, axis=1)
                i = int(np.argmin(far))
                if far[i] < clear:
                    yield f, near[i] / far[i], clear - far[i], 0.4, near[i] + eye_at[f] - wrists[f]

    def sleeve_seen(self, side, elbow, shoulder, f):
        """How far the view has the end of a sleeve in it, metres, and the nearest way out of it, to the side of the arm or down."""
        aside, up, ahead = (elbow + (shoulder - elbow) * SLEEVE_ENDS - self.eye_place[f]) @ self.eye_frame[f].T
        out = []
        for off, way in (aside, (1.0 if side == "right" else -1.0, 0.0, -WIDE * VIEW)), (up, (0.0, -1.0, -VIEW)):
            out.append(((SLEEVE - way[2] * ahead - (way[0] + way[1]) * off) / np.linalg.norm(way), unit(np.array(way)) @ self.eye_frame[f]))
        # Down is where a shoulder is: only when the way there is much longer the arm goes out by its side.
        seen, way = out[0] if out[0][0] + DOWN_RATHER < out[1][0] else out[1]
        return (seen, way) if ahead > -0.02 else (0.0, way)

    def make_arm(self, side, wrists, elbows, shoulders):
        """The arm as it was measured, against the wrist, with the lengths of ours: the elbow is in the measured plane; the shoulder
        goes by the eye, keeps the end of the sleeve out of the view and comes along where the arm is too short."""
        upper, lower = self.arms.sides[side]["upper"], self.arms.sides[side]["lower"]
        count = len(wrists)
        # An arm that was bent stays so: the last of its bend goes in a frame, and that is a twitch.
        straight = np.linalg.norm(shoulders, axis=1) / (np.linalg.norm(elbows, axis=1) + np.linalg.norm(shoulders - elbows, axis=1))
        reach = gaussian_filter1d(np.minimum((1.0 + straight) / 2, REACHES), 2.0, mode="nearest") * (upper + lower)
        along = unit_rows(shoulders)
        bent = elbows - (elbows * along).sum(1)[:, None] * along
        # A straight arm has no plane: the less it is bent, the more it takes that of the moments around.
        sure = np.minimum((np.linalg.norm(bent, axis=1) / BENT) ** 2, 1.0) + 1e-4
        second = np.diff(np.eye(count), 2, axis=0)
        off = np.linalg.norm(bent, axis=1)
        bent = np.linalg.solve(np.diag(sure) + 8.0 * second.T @ second, sure[:, None] * unit_rows(bent))

        def elbow_of(f, shoulder):
            return joint_between(shoulder, np.zeros(3), upper, lower, bent[f])[0]

        def wants(aside):
            for f in range(count):
                shoulder = shoulders[f] + aside[f]
                over = np.linalg.norm(shoulder) - reach[f]
                if over > 0:
                    yield f, -unit(shoulder), over, 6.0
                    shoulder = shoulder - unit(shoulder) * over
                elbow, eye = elbow_of(f, shoulder), self.eye_place[f] - wrists[f]
                share = np.clip((eye - elbow) @ (shoulder - elbow) / upper ** 2, 0.0, 1.0)
                off = elbow + (shoulder - elbow) * share - eye
                near = np.linalg.norm(off)
                if near < BY_THE_EYE:
                    # A shoulder is under the eye: it goes down or to its side, never up over it.
                    side_way, up = self.eye_frame[f][0] * (1.0 if side == "right" else -1.0), self.eye_frame[f][1]
                    way = off / near - up * max(off @ up / near, 0.0)
                    yield f, unit(way + side_way * max(0.3 - np.linalg.norm(way), 0.0)), BY_THE_EYE - near, 2.0
                seen, way = self.sleeve_seen(side, wrists[f] + elbow, wrists[f] + shoulder, f)
                if seen > 0:
                    yield f, way, min(seen, 0.06), 2.0

        shoulders = shoulders + settle(count, wants, stiff=20.0, home=0.02, rounds=30)
        # Whatever the shoulder comes along by it does ahead of time and at ease.
        far = np.linalg.norm(shoulders, axis=1)
        short = gaussian_filter1d(maximum_filter1d(np.maximum(far - reach, 0.0), 9, mode="nearest"), 2.0, mode="nearest")
        shoulders = shoulders * (1.0 - short / far)[:, None]
        self.shoulders[side] = shoulders
        elbows = np.array([elbow_of(f, shoulder) for f, shoulder in enumerate(shoulders)])
        # A straight arm turns its elbow to the other side in a frame, and nobody sees it. Ours, bent more at that moment, takes its time.
        along = unit_rows(shoulders)
        ours = elbows - (elbows * along).sum(1)[:, None] * along
        # Its side is told from one that goes along with the arm and does not turn round it by itself.
        side_of = [unit(ours[0])]
        for way in along[1:]:
            side_of.append(unit(side_of[-1] - (side_of[-1] @ way) * way))
        side_of = np.array(side_of)
        turn = np.unwrap(np.arctan2((ours * np.cross(along, side_of)).sum(1), (ours * side_of).sum(1)))
        more = gaussian_filter1d(np.maximum(np.linalg.norm(ours, axis=1) - off, 0.0), 3.0, mode="nearest") / BENT
        slow = np.diag(more[1:-1] * AT_EASE) @ second
        turn = np.linalg.solve(np.eye(count) + second.T @ slow, turn)
        bent = side_of * np.cos(turn)[:, None] + np.cross(along, side_of) * np.sin(turn)[:, None]
        self.elbows[side] = np.array([elbow_of(f, shoulder) for f, shoulder in enumerate(shoulders)])

    def flesh(self, side, f, wrist, turn=None):
        """-> the places of a hand and its forearm, and how thick they are"""
        s = SIDES[side]
        flesh, thick = self.own.flesh(s, self.turns[side][f] if turn is None else turn, self.fingers[f] if s == "l" else FINGERS)
        way = unit(self.elbows[side][f]) * self.arms.sides[side]["lower"]
        return np.vstack([wrist + flesh, [wrist + way * share for share in ALONG_ARM]]), np.concatenate([thick, ARM_THICK])

    def blade(self, wrist, turn):
        guard, K = knife_in(wrist, turn, self.move.reverse)
        return guard + K[2] * np.linspace(0.01, TIP, 8)[:, None]

    def inside(self, side, f):
        """-> how far the hand and the forearm are in him, and the bone of his they are in"""
        places, thick = self.flesh(side, f, self.wrists[side][f])
        gap = self.man.outside(places, self.times[f])[0] - thick
        i = int(gap.argmin())
        return -gap[i], f"{'forearm' if i >= len(places) - len(ALONG_ARM) else 'hand'} is in his {self.man.bone_at(places[i], self.times[f])[6:]}"

    def target(self, side, f):
        eye, R = self.eye_place[f], self.eye_frame[f]
        fingers = self.fingers[f] if side == "left" else FINGERS
        return ((self.wrists[side][f] - eye) @ R.T, self.turns[side][f] @ R.T, fingers, self.elbows[side][f] @ R.T,
                (self.wrists[side][f] + self.shoulders[side][f] - eye) @ R.T)


# ---- the clips

def clip(frames, names, local_of):
    """-> frames, {bone: (turns, places)} of what local_of(frame) has as {bone: (R, T)}"""
    Q, T = {n: np.zeros((frames, 4)) for n in names}, {n: np.zeros((frames, 3)) for n in names}
    for f in range(frames):
        for name, (R, P) in local_of(f).items():
            q = mat_to_quat(R)
            Q[name][f], T[name][f] = -q if f and q @ Q[name][f - 1] < 0 else q, P
    return frames, {name: (Q[name], T[name]) for name in names}


def hands_clip(scene, faults):
    arms = scene.arms
    root = arms.bind["bip01"][0]

    def local_of(f):
        targets = {side: scene.target(side, f) for side in SIDES}
        for side in SIDES:
            _, short = arms.pose({side: targets[side]})
            if short > 0.03:
                faults.add(scene.times[f], f"the {side} arm is short", short)
        local, _ = arms.pose(targets)
        # The bone the knife hangs on goes with the fist.
        guard, K = knife_in(scene.wrists["right"][f], scene.turns["right"][f], scene.move.reverse)
        eye, R = scene.eye_place[f], scene.eye_frame[f]
        local["lead_gun"] = IN_GUN.T @ K @ R.T @ root.T, ((guard - eye) @ R.T - hands_clips.SHOULDERS) @ root.T
        return local

    return clip(len(scene.times), [b["name"] for b in scene.rig], local_of)


def men_names(model):
    names = [b["name"] for b in model.bones]
    return [n for n in names if n.startswith("bip01") and n != "bip01_tail"]


def man_clip(scene):
    """The first bone stands in the man's own space, every other one on the bone it hangs on."""
    man, move = scene.man, scene.move
    names = men_names(man.model)

    def local_of(f):
        world = man.own(f / FPS)
        local = {"bip01": world["bip01"]}
        for name in names[1:]:
            Rp, Pp = world[man.by_name[name]["parent"]]
            R, P = world[name]
            local[name] = R @ Rp.T, (P - Pp) @ Rp.T
        return local

    return clip(int(round((move.lets_go + MEN_STAND_AFTER) * FPS)) + 1, names, local_of)


def write_men(path, names, clips):
    blob = struct.pack("<IHH4fI", 2, 0, 0, 1.0, 0.0, 8.0, 8.0, 0)
    size = write_omf(path, 4, names, [{"name": move.name, "blob": blob} for move, _, _ in clips],
                     [encode_motion(move.name, frames, [made[n] for n in names]) for move, frames, made in clips])
    print(f"{os.path.relpath(path)}: {len(clips)} clips, {size} bytes")


# ---- what is wrong

def check(scene, faults):
    man, move, times = scene.man, scene.move, scene.times
    for side, s in SIDES.items():
        for f, time in enumerate(times):
            deep, where = scene.inside(side, f)
            if deep > 0.015 and time <= move.lets_go:
                faults.add(time, f"the {side} {where}", deep)
        # Against the same arm as it was measured: a blow is sharp by itself.
        wrists, _, elbows, shoulders = (np.array(part) for part in zip(*(scene.own.hand(s, t) for t in times)))
        jerk = lambda places: np.linalg.norm(np.diff(places, 2, axis=0), axis=1)
        for what, ours, own in (("hand", 0.0, wrists), ("elbow", scene.elbows[side], elbows), ("shoulder", scene.shoulders[side], shoulders)):
            more = jerk(scene.wrists[side] + ours) - 1.3 * maximum_filter1d(jerk(own), 5)
            if more.max() > JERK:
                faults.add(times[int(more.argmax()) + 1], f"the {side} {what} jerks", more.max())
    for number, (how, first, last) in enumerate(move.blows):
        for f in np.unique(np.linspace(first * FPS + 1, min(last, first + scene.move.holds) * FPS - 1, 4).round().astype(int)) if how != CUT else [int(round((first + last) / 2 * FPS))]:
            guard, K = knife_in(scene.wrists["right"][f], scene.turns["right"][f], move.reverse)
            place, _ = man.wound(number, times[f])
            off = np.linalg.norm(guard + K[2] * min(max((place - guard) @ K[2], 0.0), TIP) - place)
            if off > WOUND + 0.02:
                faults.add(times[f], "the blade misses the wound", off)
        for f in range(math.ceil(first * FPS), min(int(last * FPS), len(times) - 1) + 1) if how != CUT else []:
            gap = man.outside(scene.blade(scene.wrists["right"][f], scene.turns["right"][f]), times[f])[0].min()
            if gap > -0.005:
                faults.add(times[f], "the blade is in the air", gap + 0.005)
    for f, time in enumerate(times):
        for side in SIDES:
            seen, _ = scene.sleeve_seen(side, scene.wrists[side][f] + scene.elbows[side][f], scene.wrists[side][f] + scene.shoulders[side][f], f)
            if seen > 0.02:
                faults.add(time, f"the end of the {side} sleeve is seen", seen)
        if time <= move.lets_go:
            near = man.outside(scene.eye_place[f][None], time)[0][0]
            if near < FACE - 0.04:
                faults.add(time, "he is in the eye", FACE - 0.04 - near)


# ---- the table

HEAD = """; The paired kills with a knife (docs/dead-air/MODDING.md, "Knife kills"): where the blade goes and when, and how the body of the
; one with the knife moves. Written by tools/animation/knife_kills.py from knife_kills_moves.py, together with the clips of his
; hands and of the man he kills.

[item_anm_knife_kills]
hands_position      = 0, 0, 0
hands_position_16x9 = 0, 0, 0
"""

COMMON = """
[knife_kills]
enabled             = true
hands               = item_anm_knife_kills
men                 = actors\\knife_kills\\men.omf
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
; `leaves`: when it has left again. `wound`: the bone the blade goes into each time; `wound_at`, `wound_out`: the place on the
; skin and the way out of it, in the space of the bone; `wound_flow`: how it bleeds, 1 is an artery. The clip of the hands is anm_
; and the name, that of the man in the file of `men` is the name. `look`: how far the view may be turned aside, up and down. The
; rows are those of the parkour.
"""

ORDER = ["travel", "eye_turn", "eye_height", "eye_way", "eye_aside", "eye_bank", "hips_turn", "hips_height", "hips_way", "hips_aside",
         "hips_yaw", "curl", "back_twist", "head_nod", "left_foot_height", "left_foot_way", "left_foot_aside", "left_foot_turn",
         "right_foot_height", "right_foot_way", "right_foot_aside", "right_foot_turn",
         "left_hand_aside", "left_hand_height", "left_hand_way", "right_hand_aside", "right_hand_height", "right_hand_way"]
NEEDED = {"travel", "eye_height", "eye_way", "hips_height", "hips_way", "left_foot_height", "left_foot_way", "right_foot_height",
          "right_foot_way"}


def rows_of(scene):
    """The rows of the body of the one with the knife, from the ground under where he stands."""
    move, times = scene.move, scene.times
    ground = np.array([0.0, 0.0, -scene.apart])
    moments = scene.moments
    at = lambda values: np.interp(moments, times, values)
    eye = np.stack([at(scene.eye_place[:, i] - ground[i]) for i in range(3)], 1)
    rows = {"travel": [0.0] * len(moments), "eye_turn": at(scene.eye_turn), "eye_bank": at(scene.eye_bank),
            "eye_height": eye[:, 1], "eye_way": eye[:, 2], "eye_aside": eye[:, 0]}

    # The body goes under the eye: a step in with the left foot, the weight on it at the blow, and the step back.
    first, go = scene.enters[0], move.lets_go
    t = np.array(moments)
    step = smooth((t - first + 0.30) / 0.26) * (1 - smooth((t - go) / max(times[-1] - go, 0.05)))
    sinks = np.maximum(EYE - eye[:, 1], 0.0)
    struck = sum(np.exp(-((t - at_blow - 0.03) / 0.10) ** 2) for at_blow in scene.enters)
    wound = sum(np.exp(-((t - at_blow + 0.18) / 0.12) ** 2) for at_blow in scene.enters)
    ahead = np.maximum(eye[:, 2], 0.0)
    turn = 6 * step + 34 * sinks + 4 * struck + 60 * ahead
    curl = 8 * step + 26 * sinks + 3 * struck + 40 * ahead
    # From the hips to the eye goes the back, bent forward by both.
    bent = np.radians(turn + curl * 0.6)
    rows["hips_turn"], rows["curl"] = turn, curl
    rows["hips_height"] = np.minimum(eye[:, 1] - 0.70 * np.cos(bent), 0.95)
    rows["hips_way"] = eye[:, 2] - 0.70 * np.sin(bent) - 0.05
    rows["hips_aside"] = eye[:, 0] * 0.8
    rows["hips_yaw"] = 9 * wound - 14 * struck + 5 * step
    rows["back_twist"] = 12 * wound - 18 * struck
    rows["head_nod"] = rows["eye_turn"] - turn - curl
    lifts = np.sin(np.pi * np.clip((t - first + 0.30) / 0.26, 0, 1))
    rows["left_foot_height"], rows["right_foot_height"] = 0.10 + 0.07 * lifts, 0.10 + 0.05 * sinks
    rows["left_foot_way"], rows["right_foot_way"] = 0.22 * step + 0.02, -0.20 * step - 0.02
    rows["left_foot_aside"], rows["right_foot_aside"] = eye[:, 0] * 0.6 - 0.12, eye[:, 0] * 0.6 + 0.13
    rows["left_foot_turn"], rows["right_foot_turn"] = [0.0] * len(t), 18 * step
    for side in SIDES:
        for i, axis in enumerate(("aside", "height", "way")):
            rows[f"{side}_hand_{axis}"] = at(scene.wrists[side][:, i] - ground[i])
    return moments, rows


def number(v, digits):
    text = f"{v:.{digits}f}".rstrip("0").rstrip(".") if digits else f"{v:.0f}"
    return "0" if text in ("-0", "") else text


def wounds_of(scene):
    """Where the blade goes in: the bone, the place on the skin and the way out of it, both in the space of the bone, and how much
    of an artery there is."""
    man, bones, places, ways, flows = scene.man, [], [], [], []
    for i in range(len(scene.move.blows)):
        place, out = man.wound(i, 0.0)
        bones.append(man.bone_at(place, 0.0))
        R, P = man.bones(0.0)[bones[-1]]
        places.append(":".join(number(v, 3) for v in (place - P) @ R.T))
        ways.append(":".join(number(v, 2) for v in out @ R.T))
        flows.append(number(np.interp(man.off_neck(place, man.bones(0.0))[0], OF_THE_NECK, (1.0, TRUNK_BLEEDS)), 2))
    return [f"{name:<19} = {', '.join(of)}" for name, of in (("wound", bones), ("wound_at", places), ("wound_out", ways), ("wound_flow", flows))]


def section(scene):
    move = scene.move
    moments, rows = rows_of(scene)
    lines = [f"\n; {move.what}", f"[{move.name}]", f"side                = {move.side}", f"man                 = {move.state}",
             f"distance            = {number(scene.apart, 2)}", f"enters              = {', '.join(number(t, 2) for t in scene.enters)}",
             f"lets_go             = {number(move.lets_go, 2)}",
             f"leaves              = {', '.join(number(min(last if how != CUT else (first + last) / 2, move.lets_go), 2) for how, first, last in move.blows)}",
             *wounds_of(scene),
             f"look                = {move.look[0]}, {move.look[1]}", "moments             = " + ", ".join(number(t, 2) for t in moments)]
    for name in ORDER:
        digits = 1 if name.endswith(("turn", "bank", "yaw", "curl", "twist", "nod")) else 3
        values = [number(v, digits) for v in rows[name]]
        if name in NEEDED or any(v != "0" for v in values):
            lines.append(f"{name:<19} = " + ", ".join(values))
    return "\n".join(lines) + "\n"


# ---- the pictures

def sheet(path, scene, hands, meshes, columns=12, wide=356, high=200):
    from PIL import Image, ImageDraw

    move, man = scene.move, scene.man
    hands_mesh, knife = Model(os.path.join(meshes, HANDS_MESH)), Model(os.path.join(meshes, KNIFE_MESH))
    frames = np.unique(np.concatenate([np.linspace(0, len(scene.times) - 1, columns - len(scene.enters)).round(),
                                       np.round((np.array(scene.enters) + 0.08) * FPS)]).astype(int))
    picture = Image.new("RGB", (len(frames) * wide, 3 * high), "white")
    draw = ImageDraw.Draw(picture)
    for column, f in enumerate(frames):
        t, eye, R = scene.times[f], scene.eye_place[f], scene.eye_frame[f]
        skin = man.skin(min(t, move.lets_go + 0.2))[0]
        world = {name: (Rb @ R, Pb @ R + eye) for name, (Rb, Pb) in fk(scene.rig, hands, f).items()}
        arms = hands_mesh.skin(world)
        guard, K = knife_in(scene.wrists["right"][f], scene.turns["right"][f], move.reverse)
        blade = knife.places @ K + guard
        middle = np.array([0.0, 1.05 if not move.low else 0.80, -scene.apart / 2])
        for row, (stand, look, fov) in enumerate(((eye, R, 75), (middle + [1.75, 0.3, 0.1], None, 54), (middle + [-1.75, 0.3, 0.1], None, 48))):
            view = Picture(wide, high, stand, looks(stand, middle) if look is None else look, fov, scale=2)
            view.draw(skin, man.model.triangles, (150, 150, 125))
            view.draw(arms, hands_mesh.triangles, (205, 140, 105), hands_mesh.winding)
            view.draw(blade, knife.triangles, (215, 225, 240))
            picture.paste(view.image(), (column * wide, row * high))
        struck = any(a <= t <= b for _, a, b in move.blows)
        held = any(a <= t <= b for a, b in scene.own.touches["l"])
        draw.text((column * wide + 4, 3), f"{scene.times[f]:.2f} {'BLADE ' if struck else ''}{'HAND' if held else ''}", fill="black")
    picture.save(path, quality=88)


def work(job):
    """One motion by itself, so that the motions are made side by side."""
    index, meshes, folder = job
    move, faults, rig = MOVES[index], Faults(), load_rig(RIG)
    scene = Scene(rig, the_man(os.path.join(meshes, MAN_MESH)), move)
    check(scene, faults)
    frames, made = hands_clip(scene, faults)
    if folder:
        sheet(os.path.join(folder, f"{move.name}.jpg"), scene, made, meshes)
    return index, (frames, made), man_clip(scene), section(scene), faults, scene.own.eye


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--meshes", required=True, help="the folder with the models of the game")
    parser.add_argument("--only", help="look at the motions whose names have one of these in them, and write nothing")
    parser.add_argument("--sheet", help="the folder for the pictures")
    asked = parser.parse_args()

    jobs = [(i, asked.meshes, asked.sheet) for i, move in enumerate(MOVES)
            if not asked.only or any(part in move.name for part in asked.only.split(","))]
    with multiprocessing.Pool(min(len(jobs), 13)) as pool:
        done = pool.map(work, jobs, 1)
    for index, *_, faults, seat in done:
        if faults.of or asked.only:
            print(MOVES[index].name, "from the man:", np.round(seat, 2))
            faults.tell()
    if not asked.only:
        names = [MOVES[index].name for index, *_ in done]
        text = HEAD + "".join(f"anm_{n[6:]:<15} = {n}\n" for n in names) + COMMON.format(kills=", ".join(names))
        text += "".join(part for _, _, _, part, _, _ in done)
        with open(TABLE, "w", encoding="utf-8", newline="\n") as file:
            file.write(text)
        print(f"{os.path.relpath(TABLE)}: {len(names)} motions, {len(text)} bytes")
        hands_clips.write(load_rig(RIG), HANDS_OMF, [(MOVES[index], *hands) for index, hands, *_ in done])
        write_men(MEN_OMF, men_names(Model(os.path.join(asked.meshes, MAN_MESH))), [(MOVES[index], *man) for index, _, man, *_ in done])
