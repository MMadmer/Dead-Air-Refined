"""The lamps' light in the air (docs/dead-air/VOLUMETRIC_LIGHT.md, section 4), measured on the processor.

    python tools\\qa\\render\\lamp_air.py

Four checks, exit code 1 when one fails:
  - the stretch of a view ray a lamp lights (shaders/r3/da_air_lamp.h: its reach, its cone) against a sum over fine steps;
  - the light a volumetric spot adds along a view ray against the stack of slices its authored intensities were made for
    (a hundred planes across the sphere about the cone, a fortieth of the light each, times the mean of their noise), with
    the gain of da_air_lamp (r4_rendertarget_phase_froxels.cpp);
  - the round picture the traced pass has for the stock spot's projector against that texture's mean by the radius;
  - a froxel group's test of a point lamp's cube face (shaders/r3/da_froxel_lamps.cs): no group is refused a face one of
    its points falls in.
"""
import math
import pathlib
import re
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
PHASE = ROOT / "src/Layers/Vulkan/Deferred/r4_rendertarget_phase_froxels.cpp"
HEADER = ROOT / "packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_air_lamp.h"
LAMPS = ROOT / "packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_froxel_lamps.cs"

SLICES = 100
SLICE_SHARE = 1.0 / 40.0
NOISE_MEAN = 0.754
# lights\lights_spot01, the mean of its red channel round the centre at 0, 0.1 .. 1 of the half size.
SPOT_PICTURE = (0.84, 0.845, 0.848, 0.848, 0.684, 0.58, 0.459, 0.238, 0.048, 0.0, 0.0)


def beam_gain():
    a, b, c = re.search(r"kBeamGain = ([\d.]+)f / ([\d.]+)f \* ([\d.]+)f", PHASE.read_text(encoding="utf-8")).groups()
    return float(a) / float(b) * float(c)


def picture():
    level, low, high = re.search(r"return ([\d.]+)f \* \(1\.0f - smoothstep\(([\d.]+)f, ([\d.]+)f, r\)\)",
                                 HEADER.read_text(encoding="utf-8")).groups()
    return float(level), float(low), float(high)


def reach(v, lamp, inv_reach2, t):
    vv = v @ v
    m = v @ lamp / vv
    aside = lamp - v * m
    left = 1.0 / inv_reach2 - aside @ aside
    if left <= 0.0:
        return None
    half = math.sqrt(left / vv)
    t = max(t[0], m - half), min(t[1], m + half)
    return t if t[0] < t[1] else None


def cone(v, lamp, axis, cos_half, t):
    c2 = cos_half * cos_half
    dv, dl = v @ axis, -(lamp @ axis)
    a = dv * dv - c2 * (v @ v)
    a = -1e-6 if abs(a) < 1e-6 else a
    b = dv * dl + c2 * (v @ lamp)
    c = dl * dl - c2 * (lamp @ lamp)
    disc = b * b - a * c
    if disc <= 0.0 and a < 0.0:
        return None
    s = math.sqrt(max(disc, 0.0))
    q = s - b if b < 0.0 else -b - s
    r0 = q / a
    r1 = c / q if abs(q) > 1e-12 else r0
    lo, hi = min(r0, r1), max(r0, r1)
    if a > 0.0:
        t = (max(t[0], hi), t[1]) if dv > 0.0 else (t[0], min(t[1], lo))
    else:
        if dv * 0.5 * (lo + hi) + dl <= 0.0:
            return None
        t = max(t[0], lo), min(t[1], hi)
    return t if t[0] < t[1] else None


def unit(rng):
    v = rng.normal(size=3)
    return v / np.linalg.norm(v)


def lit_steps(v, lamp, axis, cos_half, inv_reach2, z):
    """Which of the depths `z` of the ray the lamp lights, and the squared distance over its reach's there."""
    d = v[None, :] * z[:, None] - lamp
    d2 = np.einsum("ij,ij->i", d, d)
    return (d2 * inv_reach2 < 1.0) & (d @ axis >= cos_half * np.sqrt(d2)), d2 * inv_reach2


def check_spans(rng, count=4000, steps=4001):
    worst = 0.0
    met = 0
    for _ in range(count):
        v = np.array([rng.uniform(-1.2, 1.2), rng.uniform(-0.7, 0.7), 1.0])
        axis, cos_half = unit(rng), math.cos(rng.uniform(0.1, math.pi / 2))
        radius = rng.uniform(1.0, 15.0)
        inv_reach2 = 1.0 / radius ** 2
        near = rng.uniform(0.1, 30.0)
        span = near, near + rng.uniform(0.05, 8.0)
        lamp = v * rng.uniform(*span) + unit(rng) * rng.uniform(0.0, 1.2) * radius
        t = reach(v, lamp, inv_reach2, span)
        t = cone(v, lamp, axis, cos_half, t) if t else None
        z = np.linspace(*span, steps)
        true = np.mean(lit_steps(v, lamp, axis, cos_half, inv_reach2, z)[0])
        met += true > 0.0
        worst = max(worst, abs((t[1] - t[0] if t else 0.0) / (span[1] - span[0]) - true))
    return worst, met


def check_beam(rng, count=3000):
    """The volume's light over the slices', the mean of many rays through spots of many shapes."""
    gain = beam_gain()
    slices = volume = 0.0
    for _ in range(count):
        range_m, half = rng.uniform(4.0, 25.0), rng.uniform(0.15, 0.7)
        distance = rng.uniform(0.4, 1.0)
        cos_half = math.cos(half)
        # The sphere about the cone, as the light's spatial takes it, and the reach in the air.
        along = range_m / (2.0 * cos_half) if half < math.pi / 4 else range_m * cos_half
        radius = along if half < math.pi / 4 else range_m * math.sin(half)
        axis = unit(rng)
        lamp = np.array([rng.uniform(-3, 3), rng.uniform(-2, 2), rng.uniform(30, 40)])
        centre = lamp + axis * along * distance
        # A ray that passes the sphere of the scaled beam.
        aim = centre + rng.uniform(-1, 1, 3) * radius * distance * 0.7
        v = aim / aim[2]
        inv_reach2 = 1.0 / (range_m * 0.95 * distance) ** 2

        def light(z):
            lit, share = lit_steps(v, lamp, axis, cos_half, inv_reach2, z)
            return np.where(lit, 1.0 - np.minimum(share, 1.0), 0.0)

        z0, z1 = centre[2] - radius * distance, centre[2] + radius * distance
        slices += np.sum(light(np.linspace(z0, z1, SLICES))) * SLICE_SHARE * NOISE_MEAN * distance
        t = reach(v, lamp, inv_reach2, (0.1, 200.0))
        t = cone(v, lamp, axis, cos_half, t) if t else None
        if t:
            z = np.linspace(t[0], t[1], 400)
            volume += np.mean(light(z)) * (t[1] - t[0]) * gain / radius
    return volume / slices


def check_picture():
    level, low, high = picture()
    r = np.arange(11) / 10.0
    s = np.clip((r - low) / (high - low), 0.0, 1.0)
    fit = level * (1.0 - s * s * (3.0 - 2.0 * s))
    true = np.array(SPOT_PICTURE)
    return np.sum(fit * r) / np.sum(true * r), np.max(np.abs(fit - true))


def check_faces(rng, groups=20000, points=64):
    """The groups refused a face that one of their points falls in, and the faces of six a group takes on average."""
    slack = float(re.search(r"across - ahead <= radius \* ([\d.]+)f", LAMPS.read_text(encoding="utf-8")).group(1))
    centre = rng.uniform(-8.0, 8.0, (groups, 3))
    radius = rng.uniform(0.1, 3.0, groups)
    inside = rng.normal(size=(groups, points, 3))
    inside *= radius[:, None, None] / np.linalg.norm(inside, axis=2, keepdims=True)
    p = centre[:, None, :] + inside
    wide = np.abs(p)
    major = np.argmax(wide, axis=2)
    lost = taken = 0
    for face in range(6):
        axis, sign = face >> 1, -1.0 if face & 1 else 1.0
        across = np.max(np.delete(np.abs(centre), axis, axis=1), axis=1)
        takes = across - sign * centre[:, axis] <= radius * slack
        falls = np.any((major == axis) & (sign * p[:, :, axis] > 0.0), axis=1)
        lost += int(np.sum(falls & ~takes))
        taken += int(np.sum(takes))
    return lost, taken / groups


def main():
    rng = np.random.default_rng(7)
    worst, met = check_spans(rng)
    ratio = check_beam(rng)
    light, off = check_picture()
    lost, faces = check_faces(rng)
    print(f"spans: {met} rays met their lamp, the lit share is off by {worst:.4f} at most")
    print(f"beam: the volume adds {ratio:.3f} of the slices' light")
    print(f"picture: {light:.3f} of the projector's light, off by {off:.3f} at most")
    print(f"faces: a group takes {faces:.2f} of a point lamp's six, {lost} refused where a froxel falls in one")
    if worst > 0.002 or abs(ratio - 1.0) > 0.03 or abs(light - 1.0) > 0.05 or off > 0.12 or lost:
        print("FAILED")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
