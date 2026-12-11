"""The Grove 11 on every core: export_grove.py installs this after it enables the add-on (the add-on's own files stay
as they are).

- The year's shade: the add-on casts every branch tip's sky samples one ray at a time through Blender's BVH from
  Python - two thirds of a large tree's growth. Here every tip's rays go to grove_accel.dll in one call, which tests
  them against the same shade casters on every core (accel/grove_accel.cpp; the same hit: a double-sided triangle at
  a distance of 0 or more). Each branch gets the same shade, photosynthesis and direction to the light.
- The lateral takeover deep-copied the node a side branch takes over at - with every branch still growing from it,
  whose originals were then dropped: here the node is copied and its branches move to the copy.

The library is built by accel/build_accel.ps1 into build/trees (and again by build() when its source is newer: grow.py
calls it once before its processes start, which would otherwise build it all at once over each other's files). The
shade test itself is accel/grove_shade.h, which the native grower (accel/grove_grow.cpp) shares.
"""
import ctypes
import os
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
SOURCES = [os.path.join(HERE, 'accel', n) for n in ('grove_accel.cpp', 'grove_shade.h')]
LIBRARY = os.path.join(REPO, 'build', 'trees', 'grove_accel.dll')

_lib = None


def build():
    """The library built when it is missing or older than its sources."""
    if not os.path.isfile(LIBRARY) or os.path.getmtime(LIBRARY) < max(os.path.getmtime(s) for s in SOURCES):
        subprocess.run(['pwsh', '-NoProfile', '-File', os.path.join(HERE, 'accel', 'build_accel.ps1')], check=True,
                       stdout=subprocess.DEVNULL)


def library():
    global _lib
    if _lib:
        return _lib
    build()
    lib = ctypes.CDLL(LIBRARY)
    lib.ga_scene.restype = ctypes.c_void_p
    lib.ga_scene.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int]
    lib.ga_free.argtypes = [ctypes.c_void_p]
    lib.ga_shade.restype = ctypes.c_int
    lib.ga_shade.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p, ctypes.c_int,
                             ctypes.c_float, ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p]
    _lib = lib
    return lib


def _floats(values):
    return (ctypes.c_float * len(values))(*values)


def shade_trees(grove, props, threads=0):
    """The add-on's calculate_shade for one grove's trees."""
    import TheGrove11.Simulation.Grove as GS
    from TheGrove11.Simulation.TreeMath import phyllotaxis_samples
    from mathutils import Vector

    # The shade casters exactly as the add-on's build_shade_bvh makes them.
    vertices, polygons, centers = [], [], []
    if props.react_enabled and props.react_shade_object is not None:
        GS.strip_environment(props.react_shade_object, props, vertices, polygons)
    GS.build_twigs_shadow(grove, props, vertices, polygons, centers, len(vertices))
    GS.shade_from_surrounding_trees(grove, props, vertices, polygons, centers, len(vertices))
    flat = [c for v in vertices for c in v]
    tris = []
    for p in polygons:
        for k in range(1, len(p) - 1):
            tris.extend((p[0], p[k], p[k + 1]))

    # The branches the add-on's recursion reaches: every tree, every living sub branch.
    branches = []
    for tree in grove:
        stack = [tree]
        while stack:
            b = stack.pop()
            branches.append(b)
            for node in b.nodes:
                for sb in node.sub_branches:
                    if not sb.dead:
                        stack.append(sb)
    samples_n = props.shade_samples
    samples = phyllotaxis_samples(samples_n)
    lib = library()
    scene = lib.ga_scene(_floats(flat), len(vertices), (ctypes.c_int * len(tris))(*tris), len(tris) // 3)
    try:
        tips = _floats([c for b in branches for c in b.nodes[-1].pos])
        dirs = _floats([c for r in samples for c in r])
        lit = (ctypes.c_int * len(branches))()
        light = (ctypes.c_float * (3 * len(branches)))()
        lib.ga_shade(scene, tips, len(branches), dirs, len(samples), 0.01, threads, lit, light)
    finally:
        lib.ga_free(scene)
    for i, b in enumerate(branches):
        n = lit[i]
        shade = (samples_n - n) / samples_n
        b.photosynthesis = (1.0 - shade) * b.power
        b.shade = shade * 1.0
        d = Vector((light[3 * i], light[3 * i + 1], light[3 * i + 2]))
        if n > 0:
            d /= n
        b.turn_to_light_direction = d


def install(threads=0):
    import TheGrove11.Simulation.Grove as GS
    import TheGrove11.Simulation.Branch as GB
    from TheGrove11.Simulation.Node import Node
    from mathutils import Vector

    def calculate_shade(grove, properties):
        print('  ' + GS.t('shade_message'))
        shade_trees(grove, properties, threads)

    def node_copy(node):
        # The takeover's copy of a node: its vectors its own, its branches moved (deepcopy gave them copies and the
        # originals went with the old node).
        c = Node.__new__(Node)
        for name in Node.__slots__:
            if hasattr(node, name):
                v = getattr(node, name)
                setattr(c, name, v.copy() if isinstance(v, Vector) else (list(v) if isinstance(v, list) else v))
        return c

    GS.calculate_shade = calculate_shade
    GB.deepcopy = node_copy
    library()


if __name__ == '__main__':
    build()
