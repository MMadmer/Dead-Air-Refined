"""The world cache of the traced light (docs/dead-air/render-features/raytracing.md 3.15), played on the processor.

    python tools\\qa\\render\\radiance_cache.py

Ports rt_cache_add (shaders/r3/rt/rt_cache.hlsli) and the resolve (rt_gi_cache.hlsl) with the constants they have now:
  - claims: many samples of many keys in a table too small for them, their reads, compare-exchanges and adds interleaved
    at random, frame after frame. No key's light may land in another's cell, all samples of a key end in one cell, a key
    keeps its cell while it is written, and the sums are the samples' own;
  - the resolve: single rays now and then converge to their mean, the screen's pixels follow a change of light at the
    share the engine gives them, and the half floats of the resolved light lose nothing that shows;
  - the integers: four times the pixels a cell takes on average fit 32 bits.
Exit code 1 when one fails.
"""
import pathlib
import re
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
HEADER = (ROOT / "packaging/dead-air-x64/compatibility/gamedata/shaders/r3/rt/rt_cache.hlsli").read_text(encoding="utf-8")
TUNING = (ROOT / "packaging/dead-air-x64/compatibility/gamedata/configs/engine/ray_tracing.ltx").read_text(encoding="ascii")


def constant(name):
    return float(re.search(rf"#define\s+{name}\s+([\d.]+)", HEADER).group(1))


STALE = constant("RT_CACHE_STALE")
HISTORY = constant("RT_CACHE_HISTORY")
SETTLED = constant("RT_CACHE_SETTLED")
SAMPLES = constant("RT_CACHE_SAMPLES")
UNIT = constant("RT_CACHE_UNIT")
LIGHT_MAX = constant("RT_CACHE_LIGHT_MAX")
BLEND, LIFE = (float(re.search(rf"^{key} = ([\d.]+)", TUNING, re.MULTILINE).group(1)) for key in ("cache_fresh", "cache_life"))


class Cell:
    __slots__ = ("owner", "total", "weight", "key", "valid", "age", "held", "light")

    def __init__(self):
        self.owner = self.total = self.weight = 0
        self.key, self.valid, self.age, self.held, self.light = 0, False, 0, 0, 0.0


def free(cell):
    return not cell.valid or cell.age > STALE


def add(table, key, light, weight, landed):
    """rt_cache_add, a step of the memory at a time."""
    own = key & (len(table) - 1)
    beside = own ^ 1
    r0, r1 = table[own], table[beside]
    first = r0.key == key or (r1.key != key and free(r0))
    second = r1.key == key or free(r1)
    yield
    for allowed, slot in ((first, own), (second, beside)):
        if not allowed:
            continue
        cell = table[slot]
        owner = cell.owner
        if owner == 0:
            cell.owner = key
        yield
        if owner in (0, key):
            cell.total += int(min(max(light, 0.0), LIGHT_MAX) * UNIT * weight + 0.5)
            yield
            cell.weight += weight
            landed.append((key, slot, light, weight))
            return


def resolve(cell, half=np.float16):
    if cell.owner:
        added = max(cell.weight, 1)
        mean = cell.total / (UNIT * added)
        light, held = mean, 0
        if cell.valid and cell.key == cell.owner:
            held = cell.held
            share = added / (held + added)
            light = cell.light + (mean - cell.light) * (min(share, BLEND) if held >= HISTORY else share)
        cell.light = float(half(light))
        cell.held = min(held + added, HISTORY)
        cell.key, cell.valid, cell.age = cell.owner, True, 0
        cell.owner = cell.total = cell.weight = 0
    elif cell.valid:
        cell.age += 1
        if cell.age > LIFE:
            cell.valid, cell.key = False, 0


def check_claims(rng, cells=64, keys=48, frames=200, samples=300):
    table = [Cell() for _ in range(cells)]
    names = rng.integers(1, 1 << 30, keys)
    homes, lost, faults = {}, 0, 0
    for frame in range(frames):
        shown = names[rng.random(keys) < 0.8]
        landed = []
        running = [add(table, int(rng.choice(shown)), float(rng.exponential(0.3)), int(SETTLED) if rng.random() < 0.5 else 1, landed)
                   for _ in range(samples)]
        while running:
            i = rng.integers(len(running))
            if next(running[i], 1) is not None:
                running[i] = running[-1]
                running.pop()
        lost += samples - len(landed)
        slots, sums, weights = {}, {}, {}
        for key, slot, light, weight in landed:
            faults += slots.setdefault(key, slot) != slot
            sums[slot] = sums.get(slot, 0) + int(light * UNIT * weight + 0.5)
            weights[slot] = weights.get(slot, 0) + weight
        for key, slot in slots.items():
            faults += table[slot].owner != key or table[slot].total != sums[slot] or table[slot].weight != weights[slot]
            faults += key in homes and homes[key] != slot and table[homes[key]].key == key
            homes[key] = slot
        for cell in table:
            resolve(cell)
    return faults, lost / (frames * samples)


def toward_zero(x):
    v = np.float16(x)
    return np.nextafter(v, np.float16(0.0)) if v > x else v


def feed(lights, weight, cell, half=np.float16):
    out = []
    for light in lights:
        if light is not None:
            cell.owner, cell.total, cell.weight = 1, int(light * UNIT * weight + 0.5), weight
        resolve(cell, half)
        out.append(cell.light)
    return np.array(out)


def check_resolve(rng, frames=20000):
    # One ray every other frame, most of them dark: the light a sixth of the hits bring.
    rays = [float(rng.exponential(1.2)) * (rng.random() < 1.0 / 6.0) if rng.random() < 0.5 else None for _ in range(frames)]
    true = np.mean([r for r in rays if r is not None])
    spread = np.std([r for r in rays if r is not None])
    tracked = feed(rays, 1, Cell(), toward_zero)[1000:]
    # A cell the screen fills, the light in it doubled: the frames until it has taken 90 % of the change.
    cell = Cell()
    feed([1.0] * 40, int(SAMPLES * SETTLED), cell)
    follow = feed([2.0] * 60, int(SAMPLES * SETTLED), cell)
    return np.mean(tracked) / true, spread / np.std(tracked), int(np.argmax(follow > 1.9)) + 1


def main():
    rng = np.random.default_rng(11)
    faults, lost = check_claims(rng)
    mean, calmer, frames = check_resolve(rng)
    room = 2.0 ** 32 / (UNIT * LIGHT_MAX * SAMPLES * SETTLED)
    print(f"claims: {faults} faults, {lost:.1%} of the samples found no cell (48 keys in 64 cells)")
    print(f"resolve: single rays settle at {mean:.3f} of their mean, {calmer:.1f} times calmer; the screen's pixels take 90 % of a "
          f"change in {frames} frames")
    print(f"integers: room for {room:.2f} times a cell's pixels")
    if faults or abs(mean - 1.0) > 0.03 or calmer < 8.0 or frames > 16 or room < 4.0:
        print("FAILED")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
