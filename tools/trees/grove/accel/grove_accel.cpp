// The Grove's shade on every core for the add-on (tools/trees/grove/grove_accel.py loads it through ctypes): the
// add-on casts one ray at a time through Blender's BVH from Python; grove_shade.h does the same test for all of a
// year's rays at once, without the interpreter's lock.

#include "grove_shade.h"

using grove_shade::Scene;

extern "C"
{
// The shade casters: `nv` vertices (x, y, z) and `nt` triangles (three vertex indices each).
__declspec(dllexport) void* ga_scene(const float* vertices, int nv, const int* triangles, int nt)
{
    return new Scene(vertices, nv, triangles, nt);
}

__declspec(dllexport) void ga_free(void* scene) { delete static_cast<Scene*>(scene); }

// grove_shade::shade over a scene of ga_scene. Returns 0.
__declspec(dllexport) int ga_shade(void* scene, const float* tips, int nt, const float* dirs, int nd, float offset,
                                   int threads, int* lit, float* light)
{
    grove_shade::shade(*static_cast<Scene*>(scene), tips, nt, dirs, nd, offset, threads, lit, light);
    return 0;
}
}
