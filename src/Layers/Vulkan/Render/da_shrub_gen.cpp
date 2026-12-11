// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shrub generator (da_shrub_gen.h). A rule-based branching model in the line of Weber and Penn (1995) and
// the production tree generators: stems from a root crown, then up to three levels of children placed along
// their parents by density, phyllotaxis and branching angle, bent by tropism and noise, cut by the crown's
// envelope. Leaves grow on the current year's growth at the axis tips; then leafy shoots fill the crown's lit
// shell, each grown toward a point of it from the nearest wood within its reach (one pass of Runions et al.'s
// space colonisation, 2007: the foliage takes the crown's volume, clumped by a noise, with holes where no wood
// reaches), and short shoots along the older wood carry the rest, until the bush reaches its species' leaf area
// index; flowers and fruits sit at the shoot tips, in the axils or on the old wood, catkins near the young tips.
// Clusters group a shoot's leaves for the middle distance, blobs the clusters for the far one.
#include "da_shrub_gen.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <queue>
#include <string_view>
#include <tuple>
#include <unordered_map>

namespace da_shrub
{
float length(V3 a) { return std::sqrt(dot(a, a)); }

V3 normalize(V3 a, V3 fallback)
{
    const float l = length(a);
    return l > 1e-8f ? a * (1.f / l) : fallback;
}

namespace
{
constexpr float kPi = 3.14159265f;
constexpr float kDeg = kPi / 180.f;
// An ovate blade fills about two thirds of its length x width.
constexpr float kBladeFill = 0.67f;
// The most blooms a grown tree's branch cards bear (flowers, fruit, cones and catkins together).
constexpr double kCardBlooms = 100000.0;
const V3 kUp{0.f, 1.f, 0.f};

// PCG32 (O'Neill 2014): small, fast, the same stream on every platform.
struct Rng
{
    uint64_t state, inc;
    explicit Rng(uint64_t seed, uint64_t seq = 0x853c49e6748fea9bULL) : state(0), inc((seq << 1u) | 1u)
    {
        next();
        state += seed;
        next();
    }
    uint32_t next()
    {
        const uint64_t old = state;
        state = old * 6364136223846793005ULL + inc;
        const uint32_t xs = uint32_t(((old >> 18u) ^ old) >> 27u);
        const uint32_t rot = uint32_t(old >> 59u);
        return (xs >> rot) | (xs << ((32u - rot) & 31u));
    }
    float u01() { return float(next() >> 8) * (1.f / 16777216.f); }
    float range(float a, float b) { return a + (b - a) * u01(); }
    float range(const float (&r)[2]) { return range(r[0], r[1]); }
    float jitter(float k) { return 1.f + k * (2.f * u01() - 1.f); }
};

float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float clampf(float v, float a, float b) { return std::min(std::max(v, a), b); }
float smooth(float a, float b, float x)
{
    const float t = clampf((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// A unit vector perpendicular to t.
V3 perpendicular(V3 t)
{
    const V3 a = std::fabs(t.y) < 0.9f ? kUp : v3(1.f, 0.f, 0.f);
    return normalize(cross(t, a));
}

// Rotate v toward w by angle (rad) in their plane (w need not be perpendicular).
V3 tilt_toward(V3 v, V3 w, float angle)
{
    const V3 p = normalize(w - v * dot(w, v), perpendicular(v));
    return normalize(v * std::cos(angle) + p * std::sin(angle), v);
}

// Rodrigues: rotate v about the unit axis k by angle a.
V3 rotate(V3 v, V3 k, float a)
{
    const float c = std::cos(a), s = std::sin(a);
    return v * c + cross(k, v) * s + k * (dot(k, v) * (1.f - c));
}

// The seasonal order of a leaf (shared by the leaflets of a compound leaf).
struct Order
{
    float rank, fall, light;
};

// A grown tree's crown: its box and the cover of its leaves in cells (0..255, x fastest, then z, then y).
struct CrownGrid
{
    V3 bmin, bmax, origin;
    float cell{};
    uint32_t nx{}, ny{}, nz{};
    std::vector<uint8_t> grid;
};

// A tree's generation state (generate_grown): its crown field - the occupancy of the crown, each occupied cell's depth
// into it, the cells by their occupancy for sampling, the crown's projected areas.
struct TreeState
{
    const CrownGrid* S{};
    int nx{}, ny{}, nz{};
    V3 o{};
    float cell{1.f};
    std::vector<float> occ, depth;
    float lo_y{}, hi_y{};
};

struct Builder
{
    const Arch& A;
    Template& T;
    Rng rng;
    float H, RW;      // height and half width of the crown
    float wood_scale; // the woody structure's lengths against the reference height
    float area = 0.f; // leaf area so far
    uint32_t wood_segments = 0;
    std::vector<float> young_from; // per axis: where its current year's growth begins (arclength)
    // The clumps' noise.
    uint32_t noise_seed = 0;
    uint32_t lump_seed = 0;
    float inv_clump = 1.f;
    // The wood the filling shoots leave, by cell (cell index -> its segments).
    V3 grid_lo{};
    float grid_cell = 1.f;
    int32_t grid_n[3]{};
    std::vector<uint32_t> grid_start, grid_items;
    // The filling shoots already leaving each quarter of a wood segment: a crowded stretch costs more, so shoots
    // spread along the twigs instead of bursting from their tips.
    std::vector<uint8_t> crowd;
    float crowd_cost = 0.f;
    // The most leaf elements (the species' max_leaves; a tree's by its leaf area and the level's budget).
    uint32_t leaf_cap = 0;
    // The vertical the axes grow toward.
    V3 vert = kUp;
    // A grown tree's crown field (generate_grown).
    TreeState* tree = nullptr;

    Builder(const Arch& a, Template& t, uint32_t seed, float h, float w)
        : A(a), T(t), rng(seed * 0x9E3779B97F4A7C15ULL + 0x1234567ULL), H(h), RW(0.5f * w),
          wood_scale(h / std::max(a.href, 0.1f)), lump_seed(seed * 2654435761u + 0x51ED27u), leaf_cap(a.max_leaves)
    {
    }

    float env_r(float y) const { return envelope_radius(A, y, H, RW); }

    // The crown's outline is lumpy, not a clipped hedge: the envelope's radius swells and dents by a fifth over a
    // value noise of about half the crown's radius (each major stem's foliage its own cloud, gaps between).
    float lump(V3 p) const
    {
        const float k = 1.f / std::max(0.45f * RW, 0.15f);
        const float x = p.x * k, y = p.y * k, z = p.z * k;
        const float fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
        const int32_t ix = int32_t(fx), iy = int32_t(fy), iz = int32_t(fz);
        const float tx = smooth(0.f, 1.f, x - fx), ty = smooth(0.f, 1.f, y - fy), tz = smooth(0.f, 1.f, z - fz);
        const auto h = [this](int32_t i, int32_t j, int32_t l) {
            uint32_t v = uint32_t(i) * 73856093u ^ uint32_t(j) * 19349663u ^ uint32_t(l) * 83492791u ^ lump_seed;
            v ^= v >> 16;
            v *= 0x7feb352du;
            v ^= v >> 15;
            v *= 0x846ca68bu;
            v ^= v >> 16;
            return float(v >> 8) * (1.f / 16777216.f);
        };
        const float x00 = lerpf(h(ix, iy, iz), h(ix + 1, iy, iz), tx), x10 = lerpf(h(ix, iy + 1, iz), h(ix + 1, iy + 1, iz), tx);
        const float x01 = lerpf(h(ix, iy, iz + 1), h(ix + 1, iy, iz + 1), tx);
        const float x11 = lerpf(h(ix, iy + 1, iz + 1), h(ix + 1, iy + 1, iz + 1), tx);
        return 1.f + 0.22f * (2.f * lerpf(lerpf(x00, x10, ty), lerpf(x01, x11, ty), tz) - 1.f);
    }
    float env_at(V3 p) const { return env_r(p.y) * lump(p); }

    // The leaf area the bush aims at: the species' LAI over the crown's larger projection, from above or from the
    // side (a tall narrow crown is seen from the side, its leaves over its side's area).
    float leaf_target() const { return A.lai * kPi * RW * std::max(RW, 0.5f * H); }

    bool inside(V3 p, float margin = 0.f) const
    {
        if (tree)
            return tree_inside(p, margin);
        if (p.y < -0.05f || p.y > H * (1.f + margin))
            return false;
        return std::sqrt(p.x * p.x + p.z * p.z) <= env_at(p) * (1.f + margin) + 1e-3f;
    }

    // Free length from p along d before the envelope.
    float free_length(V3 p, V3 d, float want) const
    {
        const float step = tree ? tree_step() : std::max(0.02f * H, 0.01f);
        float t = 0.f;
        while (t < want)
        {
            const float n = std::min(t + step, want);
            if (!inside(p + d * n, 0.04f))
                return t;
            t = n;
        }
        return want;
    }

    // How lit a point of the crown sits: the outer shell and the top get the light, the inside and the base little.
    float light_at(V3 p) const
    {
        if (tree)
            return tree_light(p);
        const float outer = clampf(std::sqrt(p.x * p.x + p.z * p.z) / std::max(env_at(p), 0.05f), 0.f, 1.f);
        const float upper = clampf(p.y / std::max(H, 0.1f), 0.f, 1.f);
        return clampf(0.12f + 0.88f * (0.6f * outer * outer + 0.4f * upper), 0.f, 1.f);
    }

    // The lower crown unfolds first (sheltered and warmer); the lit outer leaves colour and fall first.
    Order order_at(V3 p)
    {
        if (tree)
            return tree_order(p);
        const float lit = light_at(p);
        const float upper = clampf(p.y / std::max(H, 0.1f), 0.f, 1.f);
        return {clampf(0.65f * rng.u01() + 0.35f * upper, 0.f, 1.f), clampf(0.6f * rng.u01() + 0.4f * (1.f - lit), 0.f, 1.f),
            lit};
    }

    // The point, tangent and radius of an axis at arclength s.
    void sample(const Axis& ax, float s, V3& p, V3& t, float& r) const
    {
        // (A tree's axis trimmed away whole keeps its base.)
        if (!ax.segs)
        {
            p = ax.base;
            t = ax.dir;
            r = ax.r_base;
            return;
        }
        const uint32_t last = ax.first_seg + ax.segs - 1;
        uint32_t i = ax.first_seg;
        while (i < last && T.segments[i + 1].s0 <= s)
            ++i;
        const Segment& g = T.segments[i];
        const float len = std::max(length(g.b - g.a), 1e-5f);
        const float u = clampf((s - g.s0) / len, 0.f, 1.f);
        p = g.a + (g.b - g.a) * u;
        t = normalize(g.b - g.a);
        r = lerpf(g.ra, g.rb, u);
    }

    // Grows one axis: segments bent by tropism, arching and a wandering curvature, its radius tapering to the tip.
    // (r_tip: the tip's radius when given - a thorn's needle point; else a sixth of the base, a wood's at least 0.8 mm.)
    uint32_t grow(uint32_t level, V3 base, V3 dir, float len, float r0, int32_t parent, float attach, float up,
        float arch, float wobble, float seg_len, float r_tip = -1.f)
    {
        Axis ax;
        ax.base = base;
        ax.dir = dir;
        ax.level = level;
        ax.parent = parent;
        ax.attach = attach;
        ax.r_base = r0;
        ax.r_tip = r_tip >= 0.f ? r_tip : std::max(r0 * 0.15f, 0.0008f);
        ax.first_seg = uint32_t(T.segments.size());
        // (Segments of two centimetres at the least; an axis shorter than four - a hooked prickle - may take two.)
        const uint32_t n = std::max(1u, uint32_t(std::ceil(len / std::max(seg_len, std::min(0.02f, 0.5f * len)) - 1e-3f)));
        const float ds = len / float(n);
        V3 p = base, db = dir;
        float s = 0.f;
        // The axis's course: its direction under the tropism and the arching alone, and a lean off it that wanders
        // (an Ornstein-Uhlenbeck process with a correlation length of a third of a metre, its spread the species'
        // wobble) but always returns - real stems bow and swing in long curves round their heading; a fresh random
        // turn per segment averaged out to straight sticks, and an unbounded turn rate curled them into hoops.
        V3 off = v3(0.f, 0.f, 0.f);
        const float decay = std::exp(-ds / 0.35f), sigma = 1.2f * wobble * std::sqrt(1.f - decay * decay);
        // The young shoots grow on from a side bud at every node (sympodially): a small kink, side to side (not a
        // prickle, which grows no wobble).
        // (A species of strong zigzag - a hawthorn's - kinks its branches' long shoots too, at half of it.)
        const float zig = wobble <= 0.f ? 0.f : (level >= 2 ? A.zig : (level == 1 && A.zig > 0.2f ? 0.5f * A.zig : 0.f));
        // A long thin axis sags under its own weight: a cantilever's tip angle goes with its length cubed over its
        // radius squared (a 1.5 m wand of 8 mm some fifteen degrees), the curvature with the square of the length
        // still beyond, most near the base; the species' stiffness scales it (an osier's wands stand, a rose's canes
        // bow), and a stem that does not arch stiffens with its own wood (bent stools of stems lay flat on the ground).
        const float stiff = level == 0 && arch < 0.3f ? 0.3f : 1.f;
        const float sag = std::min(4e-6f * A.sag * stiff * len * len * len / std::max(r0 * r0, 1e-7f), 0.9f);
        const V3 zax = rotate(perpendicular(dir), dir, rng.u01() * 2.f * kPi);
        // (A stem rooted outside the crown's foot - a wide stool - is not held to the crown.)
        const bool held = inside(base, 0.08f);
        for (uint32_t k = 0; k < n; ++k)
        {
            // Tropism toward the vertical (or the ground), the arching of canes growing with the length, the sag.
            const float rest = std::max(len - s, 0.f);
            const float bend = (up - arch * (s / std::max(len, 1e-3f))) * ds - sag * 3.f * rest * rest / std::max(len * len * len, 1e-6f) * ds;
            if (bend > 0.f)
                db = tilt_toward(db, vert, std::min(bend, std::acos(clampf(dot(db, vert), -1.f, 1.f))));
            else if (bend < 0.f)
                db = tilt_toward(db, vert * -1.f, std::min(-bend, std::acos(clampf(-dot(db, vert), -1.f, 1.f))));
            const V3 n1 = perpendicular(db), n2 = normalize(cross(db, n1), n1);
            off = off * decay + (n1 * (rng.u01() * 2.f - 1.f) + n2 * (rng.u01() * 2.f - 1.f)) * (sigma * 1.732f);
            off = off - db * dot(off, db);
            // (At most some thirty degrees off the heading.)
            const float lo = length(off);
            if (lo > 0.6f)
                off = off * (0.6f / lo);
            V3 d = normalize(db + off, db);
            if (zig > 0.f)
                d = rotate(d, zax, (k & 1u) ? zig : -zig);
            // Keep the woody structure above the ground (an arching cane's tip too).
            V3 q = p + d * ds;
            if (tree)
            {
                // (A tree's wood keeps above its root's ground in its model's vertical.)
                if (dot(q, vert) < 0.02f && (level > 0 || k > 0))
                {
                    d = normalize(d + vert * std::max(0.15f - dot(d, vert), 0.f));
                    db = normalize(db + vert * std::max(0.15f - dot(db, vert), 0.f));
                    q = p + d * ds;
                }
            }
            else if (q.y < 0.02f && (level > 0 || k > 0))
            {
                d = normalize(v3(d.x, std::max(d.y, 0.15f), d.z));
                db = normalize(v3(db.x, std::max(db.y, 0.15f), db.z));
                q = p + d * ds;
            }
            // An axis ends where it leaves the crown (its course wanders and sags past what the straight free length
            // promised): bare rods stuck out of the crowns.
            if (held && k > 0 && !inside(q, 0.08f))
                break;
            Segment g;
            g.a = p;
            g.b = q;
            g.ra = lerpf(r0, ax.r_tip, std::pow(s / len, 0.8f));
            g.rb = lerpf(r0, ax.r_tip, std::pow((s + ds) / len, 0.8f));
            g.axis = uint32_t(T.axes.size());
            g.s0 = s;
            T.segments.push_back(g);
            p = q;
            s += ds;
        }
        ax.segs = uint32_t(T.segments.size()) - ax.first_seg;
        // A shortened axis tapers to its tip over what it grew (a blunt rod end otherwise).
        if (s < len - 1e-4f && s > 0.f)
            for (uint32_t i = ax.first_seg; i < ax.first_seg + ax.segs; ++i)
            {
                Segment& g = T.segments[i];
                const float sb = g.s0 + length(g.b - g.a);
                g.ra = lerpf(r0, ax.r_tip, std::pow(g.s0 / s, 0.8f));
                g.rb = lerpf(r0, ax.r_tip, std::pow(std::min(sb / s, 1.f), 0.8f));
            }
        ax.length = std::max(s, ds);
        T.axes.push_back(ax);
        return uint32_t(T.axes.size() - 1);
    }

    // The stems from the root crown (or one leader with whorls).
    void stems()
    {
        const float r_stem = A.stem_radius * std::pow(wood_scale, 1.2f);
        if (A.leader)
        {
            const float len = H * rng.range(A.stem_len);
            grow(0, v3(0.f, 0.f, 0.f), normalize(v3(rng.range(-0.05f, 0.05f), 1.f, rng.range(-0.05f, 0.05f))), len,
                r_stem, -1, 0.f, std::max(A.stem_up, 0.4f), 0.f, A.stem_wobble * 0.5f, A.stem_seg);
            return;
        }
        // A young bush has fewer stems.
        const float stems = rng.range(A.stems) * clampf(0.35f + 0.65f * wood_scale, 0.35f, 1.f);
        const uint32_t n = std::max(1u, uint32_t(std::lround(stems)));
        const float az0 = rng.u01() * 2.f * kPi;
        for (uint32_t i = 0; i < n; ++i)
        {
            const float az = az0 + float(i) * 2.39996323f + rng.range(-0.3f, 0.3f);
            const float rr = A.root_r * std::sqrt((float(i) + 0.5f) / float(n)) * rng.jitter(0.3f);
            const float outer = n > 1 ? std::sqrt(float(i) / float(n - 1)) : 0.f;
            const V3 out = v3(std::cos(az), 0.f, std::sin(az));
            const V3 base = out * rr;
            const float spread = lerpf(A.stem_spread[0], A.stem_spread[1], outer) * rng.jitter(0.25f) * kDeg;
            const V3 d = normalize(kUp * std::cos(spread) + out * std::sin(spread));
            // Outer stems are shorter, the centre leads.
            const float len = H * lerpf(A.stem_len[1], A.stem_len[0], outer) * rng.jitter(0.12f);
            const float flen = std::max(free_length(base + kUp * 0.01f, d, len * 1.05f), len * 0.6f);
            const float r = r_stem * rng.jitter(0.25f) * std::sqrt(std::max(flen / std::max(H, 0.1f), 0.2f));
            grow(0, base, d, flen, r, -1, 0.f, A.stem_up, A.stem_arch, A.stem_wobble, A.stem_seg);
        }
        // An old stool's dead stems, broken off low: a few grey stubs among the living ones (a coppice stool is never
        // a clean bundle of tubes out of the soil), clear of the living stems (one on a stem sleeved it).
        if (n >= 3)
        {
            const uint32_t stubs = std::min(5u, std::max(1u, uint32_t(std::lround(float(n) * 0.22f * rng.range(0.5f, 1.5f)))));
            const uint32_t live = uint32_t(T.axes.size());
            for (uint32_t i = 0; i < stubs; ++i)
            {
                V3 out{}, base{};
                bool clear = false;
                for (uint32_t tries = 0; tries < 8 && !clear; ++tries)
                {
                    const float az = rng.u01() * 2.f * kPi;
                    out = v3(std::cos(az), 0.f, std::sin(az));
                    base = out * (A.root_r * std::sqrt(rng.u01()));
                    clear = true;
                    for (uint32_t s = 0; s < live && clear; ++s)
                    {
                        const Axis& st = T.axes[s];
                        const float dx = st.base.x - base.x, dz = st.base.z - base.z;
                        clear = std::sqrt(dx * dx + dz * dz) > 2.5f * (st.r_base + r_stem) + 0.02f;
                    }
                }
                if (!clear)
                    continue;
                const float spread = rng.range(A.stem_spread[0], A.stem_spread[1]) * kDeg;
                const V3 d = normalize(kUp * std::cos(spread) + out * std::sin(spread));
                const float len = rng.range(0.08f, 0.35f) * clampf(wood_scale, 0.6f, 1.5f);
                const float r = r_stem * rng.range(0.5f, 0.9f);
                // (Tapering to its splintered end: an open tube's end would show its hollow inside.)
                const uint32_t ai = grow(0, base, d, len, r, -1, 0.f, 0.f, 0.f, A.stem_wobble, std::max(len, 0.05f));
                T.axes[ai].dead = T.axes[ai].leafless = true;
            }
        }
    }

    // Prickles or thorns: a rose's and a gooseberry's along the old wood (the stems and branches), a hawthorn's and a
    // sea buckthorn's on the young growth alone (a branch's last metres, every twig and filling shoot: the old trunks
    // of those carry none) - the axes from `first` on. Short spikes tapering to a point, leaning back toward the base,
    // a rose's broad-footed and hooked over; they ride their wood in the wind and stay leafless.
    void prickles(uint32_t first = 0)
    {
        if (A.prickle_spacing <= 0.f || A.prickle_len <= 0.f)
            return;
        const bool young = A.prickle_young > 0.f;
        const uint32_t count = uint32_t(T.axes.size());
        for (uint32_t ai = first; ai < count; ++ai)
        {
            const Axis ax = T.axes[ai];
            if (ax.leafless || (young ? ax.level < 1 : ax.level > 1))
                continue;
            const float from = young && ax.level == 1 ? std::max(ax.length - A.prickle_young, 0.f) : 0.f;
            for (float s = from + A.prickle_spacing * rng.range(0.3f, 1.f); s < ax.length * 0.97f; s += A.prickle_spacing * rng.jitter(0.35f))
            {
                V3 p, t;
                float r;
                sample(ax, s, p, t, r);
                const V3 radial = rotate(perpendicular(t), t, rng.u01() * 2.f * kPi);
                const V3 d = normalize(radial * 0.85f - t * 0.45f, radial);
                const float len = A.prickle_len * rng.jitter(0.25f);
                const float r0 = clampf(len * A.prickle_base, 0.0006f, std::max(r * 0.6f, 0.0006f));
                // A hooked one bends down over its length (two segments), a straight one is one; its point a sixth of
                // its foot, however thin (the wood's 0.8 mm floor left a thin thorn a blunt pin, wider at the tip).
                // (A hook's second half turns down by about a radian: the arching's bend at half the length is
                // arch x a quarter of it.)
                const uint32_t pi = grow(3, p + radial * (r * 0.8f), d, len, r0, int32_t(ai), s, 0.f,
                    A.prickle_hook > 0.5f ? 4.f / std::max(len, 1e-3f) : 0.f, 0.f, A.prickle_hook > 0.5f ? 0.5f * len : len,
                    r0 * 0.15f);
                T.axes[pi].leafless = true;
            }
        }
        // (After the filling shoots, the axes' young-growth marks cover the new thorns too: bare end to end.)
        while (!young_from.empty() && young_from.size() < T.axes.size())
            young_from.push_back(T.axes[young_from.size()].length);
    }

    bool is_bare(uint32_t axis) const { return axis < T.axes.size() && T.axes[axis].leafless; }

    // The children of every axis of level l-1.
    void children(uint32_t l)
    {
        const Level& L = A.level[l - 1];
        const uint32_t count = uint32_t(T.axes.size());
        for (uint32_t pi = 0; pi < count; ++pi)
        {
            if (T.axes[pi].level != l - 1 || is_bare(pi))
                continue;
            const Axis parent = T.axes[pi];
            const float s0 = parent.length * L.start, s1 = parent.length * L.end;
            const float spacing = 1.f / std::max(L.density / std::max(std::sqrt(wood_scale), 0.5f), 0.05f);
            float az = rng.u01() * 2.f * kPi;
            V3 nrm = perpendicular(parent.dir);
            // Whorls on a leader: a node every whorl_step with several branches round it.
            const bool whorl = l == 1 && A.leader && A.whorl_step > 0.f;
            const float step = whorl ? A.whorl_step * std::max(wood_scale, 0.5f) : spacing;
            for (float s = s0 + step * rng.range(0.2f, 1.f); s < s1; s += step * (whorl ? rng.jitter(0.1f) : rng.jitter(0.35f)))
            {
                V3 p, t;
                float r;
                sample(parent, s, p, t, r);
                // A frame transported along the parent.
                nrm = normalize(nrm - t * dot(nrm, t), perpendicular(t));
                const V3 bin = cross(t, nrm);
                const float u = s / std::max(parent.length, 1e-3f);
                const uint32_t per = whorl ? std::max(3u, uint32_t(std::lround(L.per_node + rng.range(-0.5f, 1.5f))))
                                           : std::max(1u, uint32_t(std::lround(L.per_node)));
                const float az_node = whorl ? rng.u01() * 2.f * kPi : az;
                for (uint32_t k = 0; k < per; ++k)
                {
                    const float a = az_node + float(k) * 2.f * kPi / float(per) + (whorl ? rng.range(-0.3f, 0.3f) : 0.f);
                    const V3 radial = nrm * std::cos(a) + bin * std::sin(a);
                    const float ang = lerpf(L.angle[0], L.angle[1], u) * rng.jitter(0.15f) * kDeg;
                    V3 d = normalize(t * std::cos(ang) + radial * std::sin(ang), t);
                    // Away from the bush's axis, toward the light.
                    const V3 outv = normalize(v3(p.x, 0.f, p.z), radial);
                    d = normalize(d + outv * L.outward, d);
                    float want = parent.length * lerpf(L.len[0], L.len[1], u) * rng.jitter(L.len_jitter);
                    want = std::min(want, free_length(p, d, want * 1.1f) * 0.97f);
                    if (want < L.min_len)
                        continue;
                    const float rc = std::max(r * L.radius, 0.0008f);
                    grow(l, p, d, want, rc, int32_t(pi), s, L.up, 0.f, L.wobble, L.seg_len);
                }
                az += L.phyllo * kDeg;
            }
        }
    }

    void add_blade(V3 base, V3 dir, float len, float wid, float leaf_area, uint32_t axis, float s, const Order& o)
    {
        Leaf f;
        f.dir = dir;
        // Across the midrib, as level as the midrib lets it, rolled at random: the blades' inclination spreads
        // round the species' mean (a crown's leaf angle distribution is never all flat).
        const V3 side = normalize(cross(vert, dir), perpendicular(dir));
        f.side = normalize(rotate(side, dir, rng.range(-0.6f, 0.6f)), side);
        f.p = base;
        f.len = len;
        f.wid = wid;
        f.axis = axis;
        f.s = s;
        f.rank = o.rank;
        f.fall = o.fall;
        f.light = o.light;
        f.area = leaf_area;
        T.leaves.push_back(f);
        area += leaf_area;
    }

    // One leaf at a node: its petiole leaves the shoot (tangent t, radius r) at p along radial, at ang (rad)
    // from the shoot.
    void leaf_at(uint32_t ai, float s, V3 p, V3 t, float r, V3 radial, float ang, float size)
    {
        V3 d = normalize(t * std::cos(ang) + radial * std::sin(ang), t);
        // Toward the horizontal, facing up (the blade's phototropism).
        const V3 h = normalize(d - vert * dot(d, vert), radial);
        d = normalize(d + (h - d) * A.leaf_flat, d);
        const V3 pb = p + radial * r + d * (A.petiole * size);
        const Order o = order_at(pb);
        const float ll = rng.range(A.leaf_len) * size, lw = rng.range(A.leaf_wid) * size;
        if (A.leaf_kind != lkCompound || A.leaflets < 1.f)
        {
            add_blade(pb, d, ll, lw, ll * lw * kBladeFill, ai, s, o);
            return;
        }
        // A compound leaf is one element: its rachis along d, the leaflets in pairs on it (and a terminal one for
        // an odd count) as wide as they splay; the pixel shader cuts them out.
        const float n = std::max(std::round(A.leaflets), 1.f);
        const float len = A.rachis * size + ll * (std::fmod(n, 2.f) > 0.5f ? 1.f : 0.5f);
        const float wid = std::max(2.f * ll * std::sin(A.leaflet_angle * kDeg), lw);
        add_blade(pb, d, len, wid, n * ll * lw * kBladeFill, ai, s, o);
    }
    void add_bloom(V3 p, V3 t, float size, uint32_t axis, float s, BloomKind kind, float droop)
    {
        Bloom b;
        V3 d = t;
        if (droop > 0.f)
            d = normalize(d + (vert * -1.f - d) * droop, vert * -1.f);
        else if (droop < 0.f)
            d = normalize(d + (vert - d) * -droop, vert);
        b.p = p;
        b.dir = d;
        b.size = size * rng.jitter(0.2f);
        b.axis = axis;
        b.s = s;
        b.rank = order_at(p).rank;
        b.kind = kind;
        T.blooms.push_back(b);
    }

    // A grown tree's flowers, fruit, catkins and cones on its leafy shoots, as the species' keys place them on a grown
    // shoot: at a shoot's tip (bloom_share of the shoots), at its foot on the old wood (as many), at its leaves' axils
    // (bloom_share of its nodes, leaf_per_node leaves a node); catkins at the axils of a shoot's outer half.
    void grown_blooms()
    {
        std::vector<uint32_t> count(T.axes.size(), 0);
        for (const Leaf& f : T.leaves)
            ++count[f.axis];
        const float size = std::max(A.bloom_size, A.fruit_size);
        const float per = std::max(std::round(A.leaf_per_node), 1.f);
        if (A.leaf_cards > 0.f)
            return card_blooms(size, per);
        if (size > 0.f && A.bloom_share > 0.f && A.bloom_place != bpAxil)
            for (uint32_t ai = 0; ai < T.axes.size(); ++ai)
            {
                if (!count[ai] || rng.u01() >= A.bloom_share)
                    continue;
                const Axis& ax = T.axes[ai];
                V3 p, t;
                float r;
                if (A.bloom_place == bpTip)
                {
                    sample(ax, ax.length, p, t, r);
                    add_bloom(p, t, size, ai, ax.length, bkFlower, A.bloom_droop);
                    continue;
                }
                sample(ax, 0.f, p, t, r);
                const V3 side = perpendicular(t);
                add_bloom(p + side * r, normalize(t + side * 0.8f, t), size, ai, 0.f, bkFlower, A.bloom_droop);
            }
        const bool axils = size > 0.f && A.bloom_share > 0.f && A.bloom_place == bpAxil, catkins = A.catkin_len > 0.f && A.catkin_share > 0.f;
        if (!axils && !catkins)
            return;
        const size_t n = T.leaves.size();
        for (size_t i = 0; i < n; ++i)
        {
            const Leaf f = T.leaves[i];
            const Axis& ax = T.axes[f.axis];
            V3 p, t;
            float r;
            sample(ax, f.s, p, t, r);
            if (axils && rng.u01() < A.bloom_share / per)
                add_bloom(f.p, normalize(t + f.dir * 0.8f, t), size, f.axis, f.s, bkFlower, A.bloom_droop);
            if (catkins && f.s > 0.45f * ax.length && rng.u01() < A.catkin_share / per)
                add_bloom(f.p, normalize(t * 0.3f + f.dir, t), A.catkin_len, f.axis, f.s, bkCatkin, A.catkin_droop * 0.85f);
        }
    }

    // A grown tree's branch cards: each stands for the leaves its leaf area holds (a conifer's tufts) and the shoots they
    // grow on, so its flowers, fruit and catkins come at the rates the generator gives each leaf or shoot, scattered over
    // the card - a shoot's tip blooms on its outer two fifths, a base's on its inner half, the catkins past its middle.
    void card_blooms(float size, float per)
    {
        const bool needles = A.leaf_kind == lkNeedles;
        // (A leaf or a tuft under a square centimetre is a species without its sizes: a card would stand for a million
        // of them, each with its share of blooms.)
        const float leaf_a = std::max(needles ? A.leaf_spacing * 2.f * A.needle_len * kBladeFill
                                              : 0.25f * (A.leaf_len[0] + A.leaf_len[1]) * (A.leaf_wid[0] + A.leaf_wid[1]) * kBladeFill,
            1e-4f);
        const float shoot_leaves = std::max(A.shoot_len / std::max(A.leaf_spacing, 0.005f) * (needles ? 1.f : per), 1.f);
        const bool flowers = size > 0.f && A.bloom_share > 0.f, catkins = A.catkin_len > 0.f && A.catkin_share > 0.f;
        if (!flowers && !catkins)
            return;
        // The flowers and the catkins a card of this leaf area bears.
        const float flower_rate = !flowers ? 0.f : (A.bloom_place == bpAxil ? A.bloom_share / per : A.bloom_share / shoot_leaves) / leaf_a;
        const float catkin_rate = catkins ? 0.55f * A.catkin_share / per / leaf_a : 0.f;
        // (Over kCardBlooms a template's blooms thin alike over every card: a species whose sizes or rates are off must
        // not fill the memory.)
        double total = 0.0;
        for (const Leaf& f : T.leaves)
            total += double(f.area) * (flower_rate + catkin_rate);
        const float thin = total > kCardBlooms ? float(kCardBlooms / total) : 1.f;
        const size_t n = T.leaves.size();
        for (size_t i = 0; i < n; ++i)
        {
            const Leaf f = T.leaves[i];
            const float area = f.area * thin;
            const auto scatter = [&](float expect, float u0, float u1, float sz, BloomKind kind, float droop) {
                for (int k = int(expect + rng.u01()); k > 0; --k)
                {
                    const float u = u0 + (u1 - u0) * rng.u01(), v = rng.u01() - 0.5f;
                    add_bloom(f.p + f.dir * (f.len * u) + f.side * (0.8f * f.wid * v), normalize(f.dir + f.side * v, f.dir), sz,
                        f.axis, f.s, kind, droop);
                }
            };
            if (flowers)
                scatter(area * flower_rate, A.bloom_place == bpTip ? 0.6f : 0.1f, A.bloom_place == bpOldWood ? 0.5f : 1.f, size,
                    bkFlower, A.bloom_droop);
            if (catkins)
                scatter(area * catkin_rate, 0.45f, 1.f, A.catkin_len, bkCatkin, A.catkin_droop * 0.85f);
        }
    }

    // Needle tufts along a shoot: one element per leaf_spacing, the needles round it.
    void tufts_on(uint32_t ai, float s_from)
    {
        const Axis& ax = T.axes[ai];
        const float step = std::max(A.leaf_spacing, 0.02f);
        for (float s = s_from; s < ax.length - 0.01f; s += step)
        {
            V3 p, t;
            float r;
            sample(ax, s, p, t, r);
            const float len = std::min(step * 1.1f, ax.length - s);
            // Younger needles at the tip are shorter.
            const float u = (s - s_from) / std::max(ax.length - s_from, 1e-3f);
            const float size = lerpf(1.f, A.tip_shrink, smooth(0.7f, 1.f, u));
            const float w = 2.f * A.needle_len * size;
            add_blade(p, t, len, w, len * w * 0.5f, ai, s, order_at(p));
        }
    }

    // Leafy sprays along a shoot (the small-leaved shrubs): one element a spray_len of shoot, its leaflets
    // leaves on it (the cut pixel shader draws them), its axil flowers and catkins.
    void sprays_on(uint32_t ai, float s_from)
    {
        const Axis& ax = T.axes[ai];
        const float step = std::max(A.spray_len, 0.03f);
        const float n = std::max(std::round(A.leaflets), 1.f);
        const float splay = 0.5f * (A.leaf_angle[0] + A.leaf_angle[1]) * kDeg;
        for (float s = std::max(s_from, 0.01f); s < ax.length - 0.015f; s += step)
        {
            V3 p, t;
            float r;
            sample(ax, s, p, t, r);
            const float len = std::min(step, ax.length - s);
            const float u = (s - s_from) / std::max(ax.length - s_from, 1e-3f);
            // A shoot's first leaves are small, the largest past its middle, the tip's shrink again.
            const float size = lerpf(1.f, A.tip_shrink, smooth(0.6f, 1.f, u)) * lerpf(0.55f, 1.f, smooth(0.f, 0.35f, u)) *
                rng.jitter(0.12f);
            const float ll = rng.range(A.leaf_len) * size, lw = rng.range(A.leaf_wid) * size;
            // A short last spray holds fewer leaves.
            const float k = len / step;
            add_blade(p, t, len, 2.f * ll * std::sin(splay) + lw, n * k * ll * lw * kBladeFill, ai, s, order_at(p));
            // A spray's axils carry at most one flower and one catkin element (one stands for the stretch's few).
            const V3 side = perpendicular(t);
            const float axils = 0.5f * n * k;
            const auto at = [&](V3& pj, V3& tj, float& sj) {
                float rj;
                sj = s + len * rng.u01();
                sample(ax, sj, pj, tj, rj);
                pj = pj + side * rj;
            };
            if (A.bloom_place == bpAxil && rng.u01() < std::min(axils * A.bloom_share, 1.f))
            {
                V3 pj, tj;
                float sj;
                at(pj, tj, sj);
                add_bloom(pj, normalize(tj + side * 0.8f, tj), std::max(A.bloom_size, A.fruit_size), ai, sj, bkFlower, A.bloom_droop);
            }
            if (A.catkin_len > 0.f && u > 0.45f && rng.u01() < std::min(axils * A.catkin_share, 1.f))
            {
                V3 pj, tj;
                float sj;
                at(pj, tj, sj);
                add_bloom(pj, normalize(tj * 0.3f + side, tj), A.catkin_len, ai, sj, bkCatkin, A.catkin_droop * 0.85f);
            }
        }
        if (A.bloom_place == bpTip && rng.u01() < A.bloom_share)
        {
            V3 p, t;
            float r;
            sample(ax, ax.length, p, t, r);
            add_bloom(p, t, std::max(A.bloom_size, A.fruit_size), ai, ax.length, bkFlower, A.bloom_droop);
        }
    }

    // The leaves of an axis's young growth from s_from to its tip, its axil flowers and catkins, its tip flower.
    void shoot_leaves(uint32_t ai, float s_from)
    {
        if (A.leaf_kind == lkNeedles)
        {
            tufts_on(ai, s_from);
            return;
        }
        if (A.leaf_kind == lkSpray)
        {
            sprays_on(ai, s_from);
            return;
        }
        const Axis ax = T.axes[ai];
        const float spacing = std::max(A.leaf_spacing, 0.005f);
        float az = rng.u01() * 2.f * kPi;
        V3 nrm = perpendicular(ax.dir);
        const uint32_t per = std::max(1u, uint32_t(std::lround(A.leaf_per_node)));
        for (float s = std::max(s_from, 0.015f) + spacing * rng.range(0.f, 1.f); s < ax.length; s += spacing * rng.jitter(0.2f))
        {
            V3 p, t;
            float r;
            sample(ax, s, p, t, r);
            nrm = normalize(nrm - t * dot(nrm, t), perpendicular(t));
            const V3 bin = cross(t, nrm);
            const float u = (s - s_from) / std::max(ax.length - s_from, 1e-3f);
            // A shoot's first leaves are small, the largest past its middle, the tip's shrink again.
            const float size = lerpf(1.f, A.tip_shrink, smooth(0.6f, 1.f, u)) * lerpf(0.55f, 1.f, smooth(0.f, 0.35f, u)) *
                rng.jitter(0.12f);
            for (uint32_t k = 0; k < per; ++k)
            {
                const float a = az + float(k) * 2.f * kPi / float(per);
                const V3 radial = nrm * std::cos(a) + bin * std::sin(a);
                leaf_at(ai, s, p, t, r, radial, rng.range(A.leaf_angle) * kDeg, size);
            }
            const V3 side = nrm * std::cos(az + kPi * 0.5f) + bin * std::sin(az + kPi * 0.5f);
            if (A.bloom_place == bpAxil && rng.u01() < A.bloom_share)
                add_bloom(p + side * r, normalize(t + side * 0.8f, t), std::max(A.bloom_size, A.fruit_size), ai, s, bkFlower,
                    A.bloom_droop);
            if (A.catkin_len > 0.f && u > 0.45f && rng.u01() < A.catkin_share)
                add_bloom(p + side * r, normalize(t * 0.3f + side, t), A.catkin_len, ai, s, bkCatkin, A.catkin_droop * 0.85f);
            az += A.leaf_phyllo * kDeg;
        }
        if (A.bloom_place == bpTip && rng.u01() < A.bloom_share)
        {
            V3 p, t;
            float r;
            sample(ax, ax.length, p, t, r);
            add_bloom(p, t, std::max(A.bloom_size, A.fruit_size), ai, ax.length, bkFlower, A.bloom_droop);
        }
    }

    // The current year's growth of every axis carries leaves: a short terminal axis all along, a longer or a
    // branched one its last shoot_len.
    void young_growth()
    {
        const uint32_t count = uint32_t(T.axes.size());
        std::vector<uint32_t> kids(count, 0);
        // (A prickle is no branch: a short axis with prickles alone is still leafy end to end.)
        for (const Axis& a : T.axes)
            if (a.parent >= 0 && !a.leafless)
                ++kids[uint32_t(a.parent)];
        young_from.assign(count, 0.f);
        for (uint32_t i = 0; i < count; ++i)
        {
            const Axis& ax = T.axes[i];
            const float young = A.shoot_len * rng.jitter(0.3f);
            const float from = !kids[i] && ax.length < young * 1.5f ? 0.f : std::max(ax.length - young, 0.f);
            const bool bare = is_bare(i);
            young_from[i] = bare ? ax.length : from;
            if (!bare)
                shoot_leaves(i, from);
        }
    }

    // A short shoot on the older wood: a few leaves splayed round its tip, or a needle tuft; its tip may flower.
    void spur(uint32_t ai, float s, V3 p, V3 t, float r)
    {
        const V3 outv = normalize(v3(p.x, 0.f, p.z), perpendicular(t));
        V3 sd = outv + vert * 0.5f + perpendicular(t) * rng.range(-0.6f, 0.6f);
        sd = normalize(sd - t * (0.6f * dot(sd, t)), outv);
        const float slen = rng.range(0.005f, 0.025f);
        const V3 tip = p + sd * (r + slen);
        if (A.leaf_kind == lkNeedles)
        {
            const float len = std::max(A.leaf_spacing, 0.02f) * rng.range(0.6f, 1.f);
            const float w = 2.f * A.needle_len * rng.range(0.8f, 1.f);
            add_blade(p + sd * r, sd, len, w, len * w * 0.5f, ai, s, order_at(tip));
            return;
        }
        if (A.leaf_kind == lkSpray)
        {
            // A spur's leaves crowd round its tip: one spray as long as its leaves.
            const float ll = rng.range(A.leaf_len), lw = rng.range(A.leaf_wid);
            const float splay = 0.5f * (A.leaf_angle[0] + A.leaf_angle[1]) * kDeg;
            const float len = std::max(ll, std::max(A.spray_len, 0.03f) * rng.range(0.5f, 0.8f));
            const float n = std::max(std::round(A.leaflets * len / std::max(A.spray_len, 0.03f)), 1.f);
            add_blade(p + sd * r, sd, len, 2.f * ll * std::sin(splay) + lw, n * ll * lw * kBladeFill, ai, s, order_at(tip));
            if ((A.bloom_place == bpOldWood || A.bloom_place == bpTip) && rng.u01() < A.bloom_share)
                add_bloom(tip, sd, std::max(A.bloom_size, A.fruit_size), ai, s, bkFlower, A.bloom_droop);
            return;
        }
        const uint32_t n = std::max(1u, uint32_t(std::lround(rng.range(A.spur_leaves))));
        const V3 u0 = perpendicular(sd), w0 = cross(sd, u0);
        const float az = rng.u01() * 2.f * kPi;
        for (uint32_t k = 0; k < n; ++k)
        {
            const float a = az + float(k) * 2.f * kPi / float(n) + rng.range(-0.3f, 0.3f);
            const V3 radial = u0 * std::cos(a) + w0 * std::sin(a);
            leaf_at(ai, s, tip, sd, 0.f, radial, rng.range(A.leaf_angle) * kDeg * 1.1f, rng.jitter(0.12f));
        }
        if ((A.bloom_place == bpOldWood || A.bloom_place == bpTip) && rng.u01() < A.bloom_share)
            add_bloom(tip, sd, std::max(A.bloom_size, A.fruit_size), ai, s, bkFlower, A.bloom_droop);
    }

    // A value noise in 0..1 over a lattice of a third of the crown (the foliage's clumps and holes).
    float clump_noise(V3 p) const
    {
        const float x = p.x * inv_clump, y = p.y * inv_clump, z = p.z * inv_clump;
        const float fx = std::floor(x), fy = std::floor(y), fz = std::floor(z);
        const int32_t ix = int32_t(fx), iy = int32_t(fy), iz = int32_t(fz);
        const float tx = smooth(0.f, 1.f, x - fx), ty = smooth(0.f, 1.f, y - fy), tz = smooth(0.f, 1.f, z - fz);
        const auto h = [this](int32_t i, int32_t j, int32_t k) {
            uint32_t v = uint32_t(i) * 73856093u ^ uint32_t(j) * 19349663u ^ uint32_t(k) * 83492791u ^ noise_seed;
            v ^= v >> 16;
            v *= 0x7feb352du;
            v ^= v >> 15;
            v *= 0x846ca68bu;
            v ^= v >> 16;
            return float(v >> 8) * (1.f / 16777216.f);
        };
        const float x00 = lerpf(h(ix, iy, iz), h(ix + 1, iy, iz), tx), x10 = lerpf(h(ix, iy + 1, iz), h(ix + 1, iy + 1, iz), tx);
        const float x01 = lerpf(h(ix, iy, iz + 1), h(ix + 1, iy, iz + 1), tx);
        const float x11 = lerpf(h(ix, iy + 1, iz + 1), h(ix + 1, iy + 1, iz + 1), tx);
        return lerpf(lerpf(x00, x10, ty), lerpf(x01, x11, ty), tz);
    }

    int32_t cell_of(float v, int32_t axis) const
    {
        const float lo = axis == 0 ? grid_lo.x : axis == 1 ? grid_lo.y : grid_lo.z;
        return std::min(std::max(int32_t(std::floor((v - lo) / grid_cell)), 0), grid_n[axis] - 1);
    }

    // The wood a filling shoot may leave, bucketed by the cells its box touches: not the stems' bare foot, nor the
    // finest level (a leaf's chain of axes stays four long; a thorn's on a shoot five, the shaders' bend chain's most).
    void build_wood_grid(float reach)
    {
        grid_cell = std::max(reach, 0.05f);
        grid_lo = v3(-RW * 1.6f - grid_cell, -grid_cell, -RW * 1.6f - grid_cell);
        grid_n[0] = grid_n[2] = int32_t(std::ceil((RW * 3.2f + 2.f * grid_cell) / grid_cell)) + 1;
        grid_n[1] = int32_t(std::ceil((H * 1.3f + 2.f * grid_cell) / grid_cell)) + 1;
        const size_t cells = size_t(grid_n[0]) * size_t(grid_n[1]) * size_t(grid_n[2]);
        std::vector<uint32_t> count(cells + 1, 0);
        const auto each_cell = [this](const Segment& g, auto&& fn) {
            const int32_t x0 = cell_of(std::min(g.a.x, g.b.x), 0), x1 = cell_of(std::max(g.a.x, g.b.x), 0);
            const int32_t y0 = cell_of(std::min(g.a.y, g.b.y), 1), y1 = cell_of(std::max(g.a.y, g.b.y), 1);
            const int32_t z0 = cell_of(std::min(g.a.z, g.b.z), 2), z1 = cell_of(std::max(g.a.z, g.b.z), 2);
            for (int32_t y = y0; y <= y1; ++y)
                for (int32_t z = z0; z <= z1; ++z)
                    for (int32_t x = x0; x <= x1; ++x)
                        fn((size_t(y) * size_t(grid_n[2]) + size_t(z)) * size_t(grid_n[0]) + size_t(x));
        };
        const auto usable = [this](const Segment& g) {
            const Axis& ax = T.axes[g.axis];
            // (A tree's: its branches, not the trunk - leafy shoots straight out of a trunk read as a hedge round it.)
            if (tree)
                return ax.level >= 1 && ax.level <= 3 && !is_bare(g.axis);
            return ax.level <= 2 && !is_bare(g.axis) && !(ax.level == 0 && g.s0 < A.fill_from * ax.length);
        };
        for (uint32_t i = 0; i < wood_segments; ++i)
            if (usable(T.segments[i]))
                each_cell(T.segments[i], [&count](size_t c) { ++count[c + 1]; });
        for (size_t c = 0; c < cells; ++c)
            count[c + 1] += count[c];
        grid_start = count;
        grid_items.assign(count[cells], 0);
        for (uint32_t i = 0; i < wood_segments; ++i)
            if (usable(T.segments[i]))
                each_cell(T.segments[i], [this, &count, i](size_t c) { grid_items[count[c]++] = i; });
    }

    // The nearest usable wood to p within reach, a thick stem counting farther than a twig (the leafy shoots
    // leave the young wood): its segment and the share along it.
    bool nearest_wood(V3 p, float reach, uint32_t& seg, float& at, float& dist) const
    {
        const int32_t cx = cell_of(p.x, 0), cy = cell_of(p.y, 1), cz = cell_of(p.z, 2);
        float best = 1e30f;
        for (int32_t y = std::max(cy - 1, 0); y <= std::min(cy + 1, grid_n[1] - 1); ++y)
            for (int32_t z = std::max(cz - 1, 0); z <= std::min(cz + 1, grid_n[2] - 1); ++z)
                for (int32_t x = std::max(cx - 1, 0); x <= std::min(cx + 1, grid_n[0] - 1); ++x)
                {
                    const size_t c = (size_t(y) * size_t(grid_n[2]) + size_t(z)) * size_t(grid_n[0]) + size_t(x);
                    for (uint32_t k = grid_start[c]; k < grid_start[c + 1]; ++k)
                    {
                        const Segment& g = T.segments[grid_items[k]];
                        const V3 ab = g.b - g.a;
                        const float u = clampf(dot(p - g.a, ab) / std::max(dot(ab, ab), 1e-8f), 0.f, 1.f);
                        const float d = length(p - (g.a + ab * u));
                        if (d > reach)
                            continue;
                        const uint32_t q = grid_items[k] * 4u + std::min(uint32_t(u * 4.f), 3u);
                        const float cost = d + 6.f * lerpf(g.ra, g.rb, u) + crowd_cost * float(crowd[q]);
                        if (cost < best)
                        {
                            best = cost;
                            seg = grid_items[k];
                            at = u;
                            dist = d;
                        }
                    }
                }
        return best < 1e29f;
    }

    // Leafy shoots toward the light: points of the crown's lit shell (by light and the clumps' noise), each grown
    // to from the nearest wood within reach, until the foliage reaches its share of the leaf area (or the wood
    // reaches no more of the shell).
    void fill()
    {
        const float target = leaf_target() * (1.f - clampf(A.spur_share, 0.f, 1.f));
        if (area >= target || A.fill_len[1] < 0.02f || T.leaves.size() >= leaf_cap)
            return;
        // A filling shoot is a current year's shoot: some ten to thirty centimetres (longer ones crossed the empty air
        // to the crown's surface as straight wires); the crown's surface the wood does not reach the spurs fill.
        const float max_len = std::min(A.fill_len[1], 0.32f), reach = max_len * 1.2f;
        build_wood_grid(reach);
        if (grid_items.empty())
            return;
        crowd.assign(size_t(wood_segments) * 4u, 0);
        crowd_cost = 0.3f * reach;
        noise_seed = rng.next();
        inv_clump = 1.f / clampf(0.3f * RW + 0.2f, 0.3f, 1.2f);
        const float shell = clampf(A.fill_shell, 0.05f, 1.f);
        uint32_t misses = 0, tries = 0;
        // The spurs keep their share of the elements too.
        const size_t cap = size_t(float(leaf_cap) * (1.f - clampf(A.spur_share, 0.f, 0.9f)));
        const uint32_t max_tries = 400000u;
        while (area < target && T.leaves.size() < cap && misses < 3000 && tries < max_tries)
        {
            ++tries;
            V3 p;
            // Uniform in the crown's cylinder, kept in the envelope's shell: within its depth of the side, or of the
            // top above the point (the crown closes over its middle).
            const float y = H * rng.u01();
            const float rr = RW * 1.25f * std::sqrt(rng.u01());
            const float az = rng.u01() * 2.f * kPi;
            p = v3(std::cos(az) * rr, y, std::sin(az) * rr);
            const float R = env_at(p);
            if (rr > R)
                continue;
            const float up = shell * 0.5f * std::min(RW, H);
            if (rr < R * (1.f - shell) && y + up < H && rr <= env_at(v3(p.x, y + up, p.z)))
                continue;
            const float lit = light_at(p);
            if (rng.u01() > lit * lit * lerpf(1.f, smooth(0.3f, 0.75f, clump_noise(p)), A.fill_clump))
                continue;
            uint32_t si = 0;
            float su = 0.f, dist = 0.f;
            if (!nearest_wood(p, reach, si, su, dist))
            {
                ++misses;
                continue;
            }
            const Segment g = T.segments[si];
            // A point past the twig's end would hang every shoot from its tip: they leave along its last stretch.
            if (su > 0.9f)
                su = rng.range(0.45f, 1.f);
            const uint32_t qc = si * 4u + std::min(uint32_t(su * 4.f), 3u);
            crowd[qc] = uint8_t(std::min(crowd[qc] + 1, 255));
            const V3 q = g.a + (g.b - g.a) * su;
            const V3 tg = normalize(g.b - g.a);
            V3 d = normalize(p - q, tg);
            // Not back along the parent, and up and out toward the light.
            const float back = dot(d, tg);
            if (back < -0.25f)
                d = normalize(d + tg * ((-0.25f - back) * 1.5f), d);
            const V3 outv = normalize(v3(p.x, 0.f, p.z), d);
            d = normalize(d + vert * (A.fill_up * (1.f - std::max(dot(d, vert), 0.f))) + outv * 0.15f, d);
            float len = clampf(std::max(dist, A.fill_len[0]) * rng.range(0.9f, 1.15f), std::min(A.fill_len[0], max_len), max_len);
            len = std::min(len, free_length(q, d, len * 1.05f) * 0.97f);
            if (len < A.fill_len[0] * 0.5f)
            {
                ++misses;
                continue;
            }
            misses = 0;
            const float rq = lerpf(g.ra, g.rb, su);
            const float r0 = clampf(0.0011f + 0.004f * len, 0.0009f, std::max(std::min(rq * 0.7f, 0.006f), 0.0009f));
            // It bends on the way as the species' shoots turn, node by node (a birch's hang).
            const uint32_t ai = grow(3, q, d, len, r0, int32_t(g.axis), g.s0 + su * length(g.b - g.a), 2.f * A.fill_up, 0.f, 0.25f,
                clampf(len / 2.5f, 0.06f, 0.12f));
            young_from.push_back(0.f);
            shoot_leaves(ai, 0.f);
        }
    }

    // Short shoots along the older wood, by its length and light, until the leaf area reaches the species' LAI.
    void spurs()
    {
        // (Every broadleaf: what the filling shoots could not reach, the short shoots on the older wood carry - in a real
        // crown most of the inner leaf area sits on them. A conifer's needles stay on its shoots: tufts sticking out of
        // its old wood read as starbursts.)
        const float target = leaf_target();
        if (area >= target || (A.spur_share <= 0.f && A.leaf_kind == lkNeedles))
            return;
        std::vector<float> cum;
        std::vector<uint32_t> segs;
        float total = 0.f;
        for (uint32_t i = 0; i < wood_segments; ++i)
        {
            const Segment& g = T.segments[i];
            const Axis& ax = T.axes[g.axis];
            // Not the young growth, which already leafs, nor the bare lower stems.
            if (g.s0 >= young_from[g.axis] || is_bare(g.axis))
                continue;
            const V3 m = (g.a + g.b) * 0.5f;
            if (ax.level == 0 && m.y < 0.35f * H)
                continue;
            const float l = light_at(m);
            const float w = length(g.b - g.a) * l * l;
            if (w <= 0.f)
                continue;
            total += w;
            cum.push_back(total);
            segs.push_back(i);
        }
        if (total <= 0.f)
            return;
        while (area < target && T.leaves.size() < leaf_cap)
        {
            const size_t k = std::min<size_t>(size_t(std::lower_bound(cum.begin(), cum.end(), rng.u01() * total) - cum.begin()),
                cum.size() - 1);
            const Segment& g = T.segments[segs[k]];
            const float u = rng.u01();
            const float len = length(g.b - g.a);
            spur(g.axis, g.s0 + u * len, g.a + (g.b - g.a) * u, normalize(g.b - g.a), lerpf(g.ra, g.rb, u));
        }
    }

    // Over the cap leaves go - a tree's alike from every part of its crown (even_order), a shrub's least lit first;
    // then the leaves and blooms sorted by axis and arclength (the clusters take a shoot's stretches in order).
    void finish_leaves()
    {
        if (T.leaves.size() > leaf_cap)
        {
            std::vector<std::pair<float, uint32_t>> order(T.leaves.size());
            if (tree)
            {
                std::vector<V3> at(T.leaves.size());
                std::vector<float> pri(T.leaves.size());
                for (uint32_t i = 0; i < T.leaves.size(); ++i)
                {
                    at[i] = T.leaves[i].p;
                    pri[i] = rng.u01();
                }
                const std::vector<uint32_t> even = even_order(at, pri, rng.next());
                for (uint32_t i = 0; i < T.leaves.size(); ++i)
                    order[i] = {0.f, even[i]};
            }
            else
            {
                for (uint32_t i = 0; i < T.leaves.size(); ++i)
                    order[i] = {T.leaves[i].light + 0.2f * rng.u01(), i};
                std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            }
            // (A tree's kept leaves grow by as much as the crown lost, a third at the most: its cover holds.)
            const float k = tree ? std::min(std::sqrt(float(T.leaves.size()) / float(leaf_cap)), 1.3f) : 1.f;
            std::vector<Leaf> kept(leaf_cap);
            for (uint32_t i = 0; i < leaf_cap; ++i)
            {
                Leaf f = T.leaves[order[i].second];
                f.len *= k;
                f.wid *= k;
                f.area *= k * k;
                kept[i] = f;
            }
            T.leaves.swap(kept);
        }
        const auto by_axis = [](const auto& a, const auto& b) { return a.axis != b.axis ? a.axis < b.axis : a.s < b.s; };
        std::stable_sort(T.leaves.begin(), T.leaves.end(), by_axis);
        std::stable_sort(T.blooms.begin(), T.blooms.end(), by_axis);
    }

    // The sky each leaf, bloom and wood segment sees past the rest of the crown (the production foliage tools' baked
    // occlusion): the leaf area splatted over a grid of a sixteenth of the bush, each cell's view of the upper
    // hemisphere marched through it in twelve cosine-weighted directions - a step of l through a leaf area density d
    // lets exp(-0.5 d l) through (a spherical leaf angle distribution, Ross and Nilson) - and each element
    // interpolated from the cells round it. Measured over a pack of summer photos, a crown's darkest tenth is a
    // twentieth of its lit leaves; a guess from a point's height and radius left it at a fifth (the crown flat and
    // pale against the meadow). The light the leaves scatter on, the shaders' floor, is not in it. A leaf's
    // exposure, the order the pixel floor thins the crown in, adds the ground's light from below (six directions, a
    // third of the sky's for a meadow's albedo): by the sky alone the crown's lower side, open to the meadow, ranked
    // with its inside and thinned with it at distance, a see-through skirt.
    void sky_visibility()
    {
        if (T.leaves.empty())
            return;
        const auto mid = [](const Leaf& f) { return f.p + f.dir * (0.5f * f.len); };
        float lo[3]{1e9f, 1e9f, 1e9f}, hi[3]{-1e9f, -1e9f, -1e9f};
        for (const Leaf& f : T.leaves)
        {
            const V3 m = mid(f);
            const float c[3]{m.x, m.y, m.z};
            for (int a = 0; a < 3; ++a)
            {
                lo[a] = std::min(lo[a], c[a]);
                hi[a] = std::max(hi[a], c[a]);
            }
        }
        // (A tree's grid is finer: cells of about half a metre, 64 a side at the most.)
        const float extent = std::max(hi[0] - lo[0], std::max(hi[1] - lo[1], hi[2] - lo[2]));
        const float cell = tree ? std::max(extent / 60.f, 0.45f) : std::max(extent / 16.f, 0.04f);
        int n[3];
        float o[3];
        for (int a = 0; a < 3; ++a)
        {
            n[a] = int(std::ceil((hi[a] - lo[a]) / cell)) + 4; // at most 21: the cell is a sixteenth of the extent (a tree's 64)
            o[a] = 0.5f * (lo[a] + hi[a]) - 0.5f * cell * float(n[a]);
        }
        const auto at = [&n](int x, int y, int z) { return size_t((z * n[1] + y) * n[0] + x); };
        // The cell coordinates of a point (cell centres at whole numbers).
        const auto grid = [&o, cell](V3 p, float (&g)[3]) {
            g[0] = (p.x - o[0]) / cell - 0.5f;
            g[1] = (p.y - o[1]) / cell - 0.5f;
            g[2] = (p.z - o[2]) / cell - 0.5f;
        };
        // Trilinear weights of the eight cells round g (clamped into the grid).
        const auto corners = [&n, &at](const float (&g)[3], size_t (&idx)[8], float (&w)[8]) {
            int i0[3];
            float t[3];
            for (int a = 0; a < 3; ++a)
            {
                const float c = clampf(g[a], 0.f, float(n[a] - 1) - 1e-3f);
                i0[a] = std::min(int(c), n[a] - 2);
                t[a] = clampf(c - float(i0[a]), 0.f, 1.f);
            }
            for (int k = 0; k < 8; ++k)
            {
                const int dx = k & 1, dy = (k >> 1) & 1, dz = k >> 2;
                idx[k] = at(std::min(i0[0] + dx, n[0] - 1), std::min(i0[1] + dy, n[1] - 1), std::min(i0[2] + dz, n[2] - 1));
                w[k] = (dx ? t[0] : 1.f - t[0]) * (dy ? t[1] : 1.f - t[1]) * (dz ? t[2] : 1.f - t[2]);
            }
        };
        // Leaf area density (m2 per m3), each leaf splatted over its eight cells.
        std::vector<float> lad(size_t(n[0]) * n[1] * n[2], 0.f);
        const float inv_vol = 1.f / (cell * cell * cell);
        for (const Leaf& f : T.leaves)
        {
            float g[3], w[8];
            size_t idx[8];
            grid(mid(f), g);
            corners(g, idx, w);
            for (int k = 0; k < 8; ++k)
                lad[idx[k]] += f.area * w[k] * inv_vol;
        }
        // Twelve directions over the upper hemisphere and six over the lower, cosine-weighted (equal weights),
        // golden-angle spirals.
        V3 up[12], down[6];
        for (int i = 0; i < 12; ++i)
        {
            const float u = (float(i) + 0.5f) / 12.f, r = std::sqrt(u), phi = 2.39996323f * float(i);
            up[i] = v3(r * std::cos(phi), std::sqrt(1.f - u), r * std::sin(phi));
        }
        for (int i = 0; i < 6; ++i)
        {
            const float u = (float(i) + 0.5f) / 6.f, r = std::sqrt(u), phi = 2.39996323f * float(i) + 1.f;
            down[i] = v3(r * std::cos(phi), -std::sqrt(1.f - u), r * std::sin(phi));
        }
        // Half a cell's path through the cell's own leaves, then a cell at a time to the grid's edge.
        const auto through = [&](int x, int y, int z, V3 d, float own) {
            float tau = own;
            for (int k = 1; k < 64 && tau < 8.f; ++k)
            {
                const float s = float(k);
                const int cx = int(std::floor(float(x) + 0.5f + d.x * s)), cy = int(std::floor(float(y) + 0.5f + d.y * s)),
                          cz = int(std::floor(float(z) + 0.5f + d.z * s));
                if (cx < 0 || cy < 0 || cz < 0 || cx >= n[0] || cy >= n[1] || cz >= n[2])
                    break;
                tau += 0.5f * lad[at(cx, cy, cz)] * cell;
            }
            return std::exp(-tau);
        };
        std::vector<float> vis(lad.size(), 1.f), opened(lad.size(), 1.f);
        for (int z = 0; z < n[2]; ++z)
            for (int y = 0; y < n[1]; ++y)
                for (int x = 0; x < n[0]; ++x)
                {
                    const float own = 0.25f * lad[at(x, y, z)] * cell;
                    float above = 0.f, below = 0.f;
                    for (const V3& d : up)
                        above += through(x, y, z, d, own);
                    for (const V3& d : down)
                        below += through(x, y, z, d, own);
                    vis[at(x, y, z)] = above / 12.f;
                    opened[at(x, y, z)] = std::min(above / 12.f + 0.3f * below / 6.f, 1.f);
                }
        const auto sample = [&](const std::vector<float>& field, V3 p) {
            float g[3], w[8];
            size_t idx[8];
            grid(p, g);
            corners(g, idx, w);
            float v = 0.f;
            for (int k = 0; k < 8; ++k)
                v += field[idx[k]] * w[k];
            return clampf(v, 0.f, 1.f);
        };
        for (Leaf& f : T.leaves)
        {
            f.light = sample(vis, mid(f));
            f.exposure = sample(opened, mid(f));
        }
        for (Bloom& b : T.blooms)
            b.vis = sample(vis, b.p);
        for (Segment& sg : T.segments)
            sg.vis = sample(vis, (sg.a + sg.b) * 0.5f);
    }

    // Each axis's bend under the reference wind and its natural frequency: a slender, thin axis bends further
    // and swings faster than a stem (a cantilever's tip slope grows with its length over its radius).
    void mechanics()
    {
        static constexpr float kLevelFreq[4] = {0.9f, 1.5f, 2.3f, 3.1f};
        for (Axis& ax : T.axes)
        {
            const float r = std::max(ax.r_base, 0.0015f);
            ax.flex = clampf(0.35f * ax.length / (ax.length + 0.5f) * std::pow(0.004f / r, 0.8f), 0.03f, 0.6f);
            // (A prickle and a dead stub are rigid: they ride their wood.)
            if (ax.leafless)
                ax.flex = 0.f;
            ax.freq = kLevelFreq[std::min(ax.level, 3u)] * clampf(1.f / std::sqrt(std::max(ax.length, 0.05f) / 0.6f), 0.7f, 1.5f);
        }
    }
    // The leaves an element stands for (a cluster draws them one to a cell): a spray's, a compound leaf's leaflets,
    // one otherwise.
    float leaves_of(const Leaf& f) const
    {
        if (A.leaf_kind == lkSpray)
            return std::max(std::round(A.leaflets * f.len / std::max(A.spray_len, 0.03f)), 1.f);
        return A.leaf_kind == lkCompound ? std::max(std::round(A.leaflets), 1.f) : 1.f;
    }

    // Clusters: the leaves in cells of a hand's span or two of the crown (a bigger crown, bigger cells), one element
    // each in the middle distance; it bends with the shoot that holds most of its leaf area.
    void clusters()
    {
        // (A tree's cells reach about a metre.)
        const float cell = clampf(0.1f * std::sqrt(RW * H) + 0.18f, 0.25f, tree ? 1.f : 0.55f);
        const auto key_of = [cell](V3 p) {
            const auto c = [cell](float v) { return uint64_t(int64_t(std::floor(v / cell)) + 4096) & 0x1FFFFF; };
            return (c(p.x) << 42) | (c(p.y) << 21) | c(p.z);
        };
        std::vector<std::pair<uint64_t, uint32_t>> keyed(T.leaves.size());
        for (uint32_t i = 0; i < T.leaves.size(); ++i)
            keyed[i] = {key_of(T.leaves[i].p + T.leaves[i].dir * (0.5f * T.leaves[i].len)), i};
        std::sort(keyed.begin(), keyed.end());
        // The blooms by cell with their areas (a head or a fruit cluster about half its size squared, a catkin a
        // third): a cluster draws them as cells the size of its leaves, so they count in leaves' worth of area - an
        // elder's flat heads show from afar, a hazel's nuts do not.
        std::vector<std::pair<uint64_t, float>> bloom_keys(T.blooms.size());
        for (size_t i = 0; i < T.blooms.size(); ++i)
        {
            const Bloom& b = T.blooms[i];
            bloom_keys[i] = {key_of(b.p), b.size * b.size * (b.kind == bkCatkin ? 0.3f : 0.5f)};
        }
        std::sort(bloom_keys.begin(), bloom_keys.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        size_t i = 0;
        while (i < keyed.size())
        {
            size_t j = i;
            V3 c{}, n{};
            float area_c = 0.f, rank = 0.f, fall = 0.f, lit = 0.f, expo = 0.f, count = 0.f, best = -1.f;
            uint32_t lead = keyed[i].second;
            while (j < keyed.size() && keyed[j].first == keyed[i].first)
            {
                const Leaf& f = T.leaves[keyed[j].second];
                const float a = f.area;
                c = c + (f.p + f.dir * (0.5f * f.len)) * a;
                const V3 fn = normalize(cross(f.dir, f.side), kUp);
                n = n + (dot(fn, vert) < 0.f ? fn * -1.f : fn) * a;
                area_c += a;
                rank += f.rank * a;
                fall += f.fall * a;
                lit += f.light * a;
                expo += f.exposure * a;
                count += leaves_of(f);
                if (a > best)
                {
                    best = a;
                    lead = keyed[j].second;
                }
                ++j;
            }
            Cluster cl;
            const float inv = area_c > 0.f ? 1.f / area_c : 0.f;
            cl.c = area_c > 0.f ? c * inv : T.leaves[keyed[i].second].p;
            cl.n = normalize(n + normalize(v3(cl.c.x, 0.f, cl.c.z), kUp) * (0.5f * std::sqrt(area_c)), kUp);
            // Its radius: the leaves' area-weighted spread (a disc as wide as the farthest leaf would thin the cover
            // the shaders give its leaf area), but never under the largest leaf.
            float r2 = 0.f, r_leaf = 0.f;
            for (size_t k = i; k < j; ++k)
            {
                const Leaf& f = T.leaves[keyed[k].second];
                const V3 d = f.p + f.dir * (0.5f * f.len) - cl.c;
                r2 += (dot(d, d) + 0.25f * f.len * f.len) * f.area;
                r_leaf = std::max(r_leaf, 0.5f * f.len);
            }
            cl.r = std::max(std::max(std::sqrt(r2 * inv) * 1.4f, r_leaf), 0.02f);
            cl.area = area_c;
            cl.axis = T.leaves[lead].axis;
            cl.s = T.leaves[lead].s;
            cl.first = uint32_t(i);
            cl.leaves = uint32_t(count);
            cl.rank = rank * inv;
            cl.fall = fall * inv;
            cl.light = lit * inv;
            cl.exposure = expo * inv;
            float bloom_area = 0.f;
            for (auto it = std::lower_bound(bloom_keys.begin(), bloom_keys.end(), keyed[i].first,
                     [](const auto& e, uint64_t k) { return e.first < k; });
                 it != bloom_keys.end() && it->first == keyed[i].first; ++it)
                bloom_area += it->second;
            // Rounded by the cell's own hash, so the fractions of a cell add up over the bush.
            const float leaf_mean = count > 0.f ? area_c / count : 1.f;
            const float eq = std::min(bloom_area / std::max(leaf_mean, 1e-5f), 255.f);
            uint32_t kh = uint32_t(keyed[i].first ^ (keyed[i].first >> 32)) * 0x9E3779B1u;
            kh ^= kh >> 15;
            cl.blooms = uint32_t(eq + float(kh >> 8) * (1.f / 16777216.f));
            T.clusters.push_back(cl);
            i = j;
        }
    }

    // Blobs: k-means over the clusters, weighted by their leaf area.
    void blobs()
    {
        if (T.clusters.empty())
            return;
        // (Many small blobs: a dozen large ones read as stacked discs, the crown's clumps and gaps lost; forty over a
        // large bush reached past its shoots - a dog rose's blobs into the sky over its arching canes.)
        // (A tree's crown: 64 to 512 blobs, larger ones; a conifer's up to 2048 smaller ones - its whorls' tiers and its
        // spire are its silhouette, and 512 blobs of a metre made a forty-metre spruce a lumpy column.)
        const bool needles = A.leaf_kind == lkNeedles;
        const uint32_t k = tree ? uint32_t(clampf(std::round(T.leaf_area / (needles ? 0.25f : 0.6f)), needles ? 128.f : 64.f, needles ? 2048.f : 512.f))
                                : uint32_t(clampf(std::round(T.leaf_area / 0.15f), 6.f, 64.f));
        std::vector<V3> centre(k);
        for (uint32_t i = 0; i < k; ++i)
            centre[i] = T.clusters[(size_t(i) * T.clusters.size()) / k].c;
        std::vector<uint32_t> owner(T.clusters.size(), 0);
        for (int iter = 0; iter < 10; ++iter)
        {
            for (size_t c = 0; c < T.clusters.size(); ++c)
            {
                float best = 1e30f;
                for (uint32_t i = 0; i < k; ++i)
                {
                    const V3 d = T.clusters[c].c - centre[i];
                    const float dd = dot(d, d);
                    if (dd < best)
                    {
                        best = dd;
                        owner[c] = i;
                    }
                }
            }
            std::vector<V3> sum(k);
            std::vector<float> w(k, 0.f);
            for (size_t c = 0; c < T.clusters.size(); ++c)
            {
                sum[owner[c]] = sum[owner[c]] + T.clusters[c].c * T.clusters[c].area;
                w[owner[c]] += T.clusters[c].area;
            }
            for (uint32_t i = 0; i < k; ++i)
                if (w[i] > 0.f)
                    centre[i] = sum[i] * (1.f / w[i]);
        }
        // The foliage's centre and half extents (by leaf area): a blob grown past its clusters is drawn in by its
        // growth on the crown's outside, so the outline stays where the clusters end.
        V3 cc{};
        float cw = 0.f;
        for (const Cluster& cl : T.clusters)
        {
            cc = cc + cl.c * cl.area;
            cw += cl.area;
        }
        cc = cc * (1.f / std::max(cw, 1e-6f));
        V3 ext{0.05f, 0.05f, 0.05f};
        for (const Cluster& cl : T.clusters)
            ext = v3(std::max(ext.x, std::abs(cl.c.x - cc.x)), std::max(ext.y, std::abs(cl.c.y - cc.y)), std::max(ext.z, std::abs(cl.c.z - cc.z)));
        for (uint32_t i = 0; i < k; ++i)
        {
            Blob b;
            b.c = centre[i];
            float area_b = 0.f, blooms = 0.f, leaves = 0.f, r2 = 0.f, rank = 0.f, fall = 0.f, lit = 0.f, lit_w = 0.f;
            V3 n{};
            for (size_t c = 0; c < T.clusters.size(); ++c)
            {
                if (owner[c] != i)
                    continue;
                const Cluster& cl = T.clusters[c];
                area_b += cl.area;
                blooms += float(cl.blooms);
                leaves += float(cl.leaves);
                n = n + cl.n * cl.area;
                rank += cl.rank * cl.area;
                fall += cl.fall * cl.area;
                // The sky the blob's face sees: its clusters weighted by their own (the outer ones are the ones seen;
                // a plain mean took a dense crown's dark inside onto its far face).
                lit += cl.light * cl.light * cl.area;
                lit_w += cl.light * cl.area;
                // The blob's radius: the area-weighted spread of its clusters.
                const V3 d = cl.c - centre[i];
                r2 += (dot(d, d) + cl.r * cl.r * 0.5f) * cl.area;
            }
            if (area_b <= 0.f)
                continue;
            b.area = area_b;
            // Two fifths wider than its clusters' spread, so neighbours overlap into one mass (blobs that only met
            // left the meadow showing between them: stacked coins from afar); the shadow maps take the spread
            // (r3\da_shrub_common.h SHRUB_BLOB_GROW mirrors the factor).
            constexpr float kBlobGrow = 1.4f;
            const float r_spread = std::max(std::sqrt(r2 / area_b) * 1.25f, 0.05f);
            b.r = r_spread * kBlobGrow;
            const V3 off = b.c - cc;
            const float outer = clampf(length(v3(off.x / ext.x, off.y / ext.y, off.z / ext.z)), 0.f, 1.f);
            b.pull = (b.r - r_spread) * outer;
            // (Along the crown's normal there - the gradient of the bounds' ellipsoid, the record's normal - which the
            // shadow maps push it back out along.)
            const V3 bc = (T.bmin + T.bmax) * 0.5f, be = (T.bmax - T.bmin) * 0.5f, m = b.c - bc;
            const V3 grad = v3(m.x / std::max(be.x * be.x, 1e-4f), m.y / std::max(be.y * be.y, 1e-4f), m.z / std::max(be.z * be.z, 1e-4f));
            b.c = b.c - normalize(grad, kUp) * b.pull;
            // Its leaves cover the wider disc by the share their own spread covered (r3\da_shrub_cluster_vs.h takes the
            // Beer-Lambert cover of the area over the disc, a needle tuft's projection 0.65, a leaf's 0.5): the same
            // area over a disc twice as big overlapped itself less and grew the far crowns by two fifths.
            const float proj = A.leaf_kind == lkNeedles ? 0.65f : 0.5f;
            const float cover = (1.f - std::exp(-proj * area_b / (kPi * r_spread * r_spread))) * (r_spread * r_spread) / (b.r * b.r);
            b.area = -kPi * b.r * b.r * std::log(std::max(1.f - cover, 1e-4f)) / proj;
            b.n = normalize(n, kUp);
            b.bloom_share = blooms / std::max(leaves + blooms, 1.f);
            b.rank = rank / area_b;
            b.fall = fall / area_b;
            b.light = lit_w > 0.f ? lit / lit_w : 0.f;
            T.blobs.push_back(b);
        }
    }

    // ================================================================================================
    // Grown trees (generate_grown)
    // ================================================================================================
    // A field of the crown grid (cell centres at origin + (i + 0.5) * cell) at p, trilinear; outside the grid 0.
    float tree_field(const std::vector<float>& f, V3 p) const
    {
        const TreeState& S = *tree;
        if (f.empty())
            return 0.f;
        const float gx = (p.x - S.o.x) / S.cell - 0.5f, gy = (p.y - S.o.y) / S.cell - 0.5f, gz = (p.z - S.o.z) / S.cell - 0.5f;
        const int x0 = int(std::floor(gx)), y0 = int(std::floor(gy)), z0 = int(std::floor(gz));
        const float tx = gx - float(x0), ty = gy - float(y0), tz = gz - float(z0);
        float v = 0.f;
        for (int k = 0; k < 8; ++k)
        {
            const int x = x0 + (k & 1), y = y0 + ((k >> 1) & 1), z = z0 + (k >> 2);
            if (x < 0 || y < 0 || z < 0 || x >= S.nx || y >= S.ny || z >= S.nz)
                continue;
            const float w = ((k & 1) ? tx : 1.f - tx) * (((k >> 1) & 1) ? ty : 1.f - ty) * ((k >> 2) ? tz : 1.f - tz);
            v += f[(size_t(y) * size_t(S.nz) + size_t(z)) * size_t(S.nx) + size_t(x)] * w;
        }
        return v;
    }

    // The crown's volume in its grid (generate_grown: a cell's leaf area as a cover, 1 - exp(-area / cell^2)): the cells
    // at this occupancy and above; a margin lets the wood a little past it.
    static constexpr float kCrownOcc = 0.12f;
    bool tree_inside(V3 p, float margin) const
    {
        return dot(p, vert) >= -0.05f && tree_field(tree->occ, p) >= kCrownOcc * (1.f - 2.f * margin);
    }
    float tree_step() const { return std::min(std::max(0.02f * H, 0.01f), std::max(0.5f * tree->cell, 0.05f)); }
    float tree_upper(V3 p) const { return clampf((dot(p, vert) - tree->lo_y) / std::max(tree->hi_y - tree->lo_y, 0.5f), 0.f, 1.f); }

    // How lit a point of the crown sits: the outer shell (shallow in the crown field) and the top.
    float tree_light(V3 p) const
    {
        const float outer = 1.f - clampf(tree_field(tree->depth, p), 0.f, 1.f);
        return clampf(0.12f + 0.88f * (0.6f * outer * outer + 0.4f * tree_upper(p)), 0.f, 1.f);
    }

    // A tree's leaves: leaf-out at once over the whole crown (Zahnd et al. 2023); autumn by the species' autumn_order -
    // the weight of the height (the top first: the lower crown keeps its leaves up to two weeks longer) and of the
    // shade (+ the inside first: the early-successional birch, aspen, poplar and willow; - the outside first: maple and
    // oak, Kitao et al. 2022), the rest of the order each leaf's own.
    Order tree_order(V3 p)
    {
        const float lit = tree_light(p), upper = tree_upper(p);
        const float hw = clampf(A.autumn_order[0], 0.f, 0.9f), sw = clampf(A.autumn_order[1], -0.9f, 0.9f);
        const float own = std::max(1.f - hw - std::abs(sw), 0.1f);
        const float shade = sw >= 0.f ? sw * lit : -sw * (1.f - lit);
        return {clampf(0.9f * rng.u01() + 0.1f * upper, 0.f, 1.f), clampf(own * rng.u01() + hw * (1.f - upper) + shade, 0.f, 1.f), lit};
    }

    // ---- The crown field ----
    // The crown's grid (its leaves' cover) as a field (0..1), each occupied cell's depth into the crown (a 3-4-5
    // chamfer distance to the nearest empty cell, over the deepest) and the occupied cells' heights; without a grid,
    // the upper four fifths of the wood's box as an ellipsoid.
    void tree_crown()
    {
        TreeState& S = *tree;
        const CrownGrid& K = *S.S;
        S.nx = int(K.nx);
        S.ny = int(K.ny);
        S.nz = int(K.nz);
        S.o = K.origin;
        S.cell = K.cell;
        const size_t n = size_t(S.nx) * size_t(S.ny) * size_t(S.nz);
        if (n == 0 || K.grid.size() < n || S.cell <= 0.f)
        {
            // An ellipsoid in the box's upper four fifths, on a grid of about half a metre.
            const V3 ext = K.bmax - K.bmin;
            S.cell = std::max(std::max(ext.x, std::max(ext.y, ext.z)) / 48.f, 0.25f);
            S.nx = std::max(int(std::ceil(ext.x / S.cell)), 1);
            S.ny = std::max(int(std::ceil(ext.y / S.cell)), 1);
            S.nz = std::max(int(std::ceil(ext.z / S.cell)), 1);
            S.o = K.bmin;
            S.occ.assign(size_t(S.nx) * size_t(S.ny) * size_t(S.nz), 0.f);
            const V3 c = v3(0.5f * (K.bmin.x + K.bmax.x), K.bmin.y + 0.6f * ext.y, 0.5f * (K.bmin.z + K.bmax.z));
            const V3 e = v3(std::max(0.5f * ext.x, 0.3f), std::max(0.4f * ext.y, 0.3f), std::max(0.5f * ext.z, 0.3f));
            for (int y = 0; y < S.ny; ++y)
                for (int z = 0; z < S.nz; ++z)
                    for (int x = 0; x < S.nx; ++x)
                    {
                        const V3 p = S.o + v3(float(x) + 0.5f, float(y) + 0.5f, float(z) + 0.5f) * S.cell - c;
                        const float q = (p.x * p.x) / (e.x * e.x) + (p.y * p.y) / (e.y * e.y) + (p.z * p.z) / (e.z * e.z);
                        S.occ[(size_t(y) * size_t(S.nz) + size_t(z)) * size_t(S.nx) + size_t(x)] = clampf((1.f - q) * 4.f, 0.f, 1.f);
                    }
        }
        else
        {
            S.occ.resize(n);
            for (size_t i = 0; i < n; ++i)
                S.occ[i] = float(K.grid[i]) * (1.f / 255.f);
            tree_crown_islands();
            tree_apex();
        }
        const size_t cells = S.occ.size();
        const auto at = [&S](int x, int y, int z) { return (size_t(y) * size_t(S.nz) + size_t(z)) * size_t(S.nx) + size_t(x); };
        // The depth: a chamfer distance (3-4-5 in thirds of a cell) to the nearest empty cell, two passes.
        std::vector<float> dist(cells);
        for (size_t i = 0; i < cells; ++i)
            dist[i] = S.occ[i] >= kCrownOcc ? 1e9f : 0.f;
        const auto relax = [&](int x, int y, int z, int dir) {
            float& d = dist[at(x, y, z)];
            if (d == 0.f)
                return;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dz = -1; dz <= 1; ++dz)
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        // (Only the neighbours already visited in this pass's order.)
                        const int order = (dy * 3 + dz) * 3 + dx;
                        if (order * dir >= 0)
                            continue;
                        const int X = x + dx, Y = y + dy, Z = z + dz;
                        const int m = std::abs(dx) + std::abs(dy) + std::abs(dz);
                        const float w = m == 1 ? 3.f : (m == 2 ? 4.f : 5.f);
                        const float dn = (X < 0 || Y < 0 || Z < 0 || X >= S.nx || Y >= S.ny || Z >= S.nz) ? w : dist[at(X, Y, Z)] + w;
                        d = std::min(d, dn);
                    }
        };
        for (int y = 0; y < S.ny; ++y)
            for (int z = 0; z < S.nz; ++z)
                for (int x = 0; x < S.nx; ++x)
                    relax(x, y, z, 1);
        for (int y = S.ny - 1; y >= 0; --y)
            for (int z = S.nz - 1; z >= 0; --z)
                for (int x = S.nx - 1; x >= 0; --x)
                    relax(x, y, z, -1);
        float deepest = 1.f;
        for (const float d : dist)
            if (d < 1e8f)
                deepest = std::max(deepest, d);
        S.depth.assign(cells, 1.f);
        S.lo_y = 1e9f;
        S.hi_y = -1e9f;
        for (int y = 0; y < S.ny; ++y)
            for (int z = 0; z < S.nz; ++z)
                for (int x = 0; x < S.nx; ++x)
                {
                    const size_t i = at(x, y, z);
                    // (The depth's distance is in thirds of a cell; the surface layer at one.)
                    S.depth[i] = dist[i] > 0.f && dist[i] < 1e8f ? clampf((dist[i] - 3.f) / std::max(deepest - 3.f, 1.f), 0.f, 1.f) : 0.f;
                    if (S.occ[i] < kCrownOcc)
                        continue;
                    const float yc = S.o.y + (float(y) + 0.5f) * S.cell;
                    S.lo_y = std::min(S.lo_y, yc);
                    S.hi_y = std::max(S.hi_y, yc);
                }
        if (S.lo_y > S.hi_y)
        {
            S.lo_y = 0.f;
            S.hi_y = H;
        }
    }

    // The crown field's stray parts left out before anything grows into them: a part of the crown under 2 % of its
    // volume, or one under 15 % standing more than 1.5 m off the main body (a few cards' worth of cells: the shoots that
    // reached for them hung out of the crown as wires).
    void tree_crown_islands()
    {
        TreeState& S = *tree;
        const int nx = S.nx, ny = S.ny, nz = S.nz;
        const size_t n = S.occ.size();
        const auto at = [nx, nz](int x, int y, int z) { return (size_t(y) * size_t(nz) + size_t(z)) * size_t(nx) + size_t(x); };
        std::vector<int32_t> label(n, -1);
        std::vector<uint32_t> sizes;
        std::vector<size_t> stack;
        for (size_t i = 0; i < n; ++i)
        {
            if (label[i] >= 0 || S.occ[i] < kCrownOcc)
                continue;
            const int32_t id = int32_t(sizes.size());
            uint32_t count = 0;
            stack.assign(1, i);
            label[i] = id;
            while (!stack.empty())
            {
                const size_t c = stack.back();
                stack.pop_back();
                ++count;
                const int x = int(c % size_t(nx)), z = int((c / size_t(nx)) % size_t(nz)), y = int(c / (size_t(nx) * size_t(nz)));
                const int nb[6][3] = {{x - 1, y, z}, {x + 1, y, z}, {x, y - 1, z}, {x, y + 1, z}, {x, y, z - 1}, {x, y, z + 1}};
                for (const auto& q : nb)
                {
                    if (q[0] < 0 || q[1] < 0 || q[2] < 0 || q[0] >= nx || q[1] >= ny || q[2] >= nz)
                        continue;
                    const size_t k = at(q[0], q[1], q[2]);
                    if (label[k] < 0 && S.occ[k] >= kCrownOcc)
                    {
                        label[k] = id;
                        stack.push_back(k);
                    }
                }
            }
            sizes.push_back(count);
        }
        if (sizes.size() < 2)
            return;
        uint64_t total = 0;
        for (const uint32_t c : sizes)
            total += c;
        const int32_t main_id = int32_t(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
        // The distance from the main body (a chamfer 3-4-5 in thirds of a cell, two passes).
        std::vector<float> dist(n);
        for (size_t i = 0; i < n; ++i)
            dist[i] = label[i] == main_id ? 0.f : 1e9f;
        const auto relax = [&](int x, int y, int z, int dir) {
            float& d = dist[at(x, y, z)];
            for (int dy = -1; dy <= 1; ++dy)
                for (int dz = -1; dz <= 1; ++dz)
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        const int order = (dy * 3 + dz) * 3 + dx;
                        if (order * dir >= 0)
                            continue;
                        const int X = x + dx, Y = y + dy, Z = z + dz;
                        if (X < 0 || Y < 0 || Z < 0 || X >= nx || Y >= ny || Z >= nz)
                            continue;
                        const int m = std::abs(dx) + std::abs(dy) + std::abs(dz);
                        d = std::min(d, dist[at(X, Y, Z)] + (m == 1 ? 3.f : (m == 2 ? 4.f : 5.f)));
                    }
        };
        for (int y = 0; y < ny; ++y)
            for (int z = 0; z < nz; ++z)
                for (int x = 0; x < nx; ++x)
                    relax(x, y, z, 1);
        for (int y = ny - 1; y >= 0; --y)
            for (int z = nz - 1; z >= 0; --z)
                for (int x = nx - 1; x >= 0; --x)
                    relax(x, y, z, -1);
        std::vector<float> gap(sizes.size(), 1e9f);
        for (size_t i = 0; i < n; ++i)
            if (label[i] >= 0)
                gap[size_t(label[i])] = std::min(gap[size_t(label[i])], dist[i] * S.cell / 3.f);
        for (size_t i = 0; i < n; ++i)
        {
            if (label[i] < 0 || label[i] == main_id)
                continue;
            const double share = double(sizes[size_t(label[i])]) / double(total);
            if (share < 0.02 || (share < 0.15 && gap[size_t(label[i])] > 1.5f))
                S.occ[i] = 0.f;
        }
    }

    // Apical dominance (apex_cone): the crown field's top share narrowed to a cone from the apex, its radius going
    // linearly from the crown's own where the cone starts to the leader's at the top, and the top apex_leader metres
    // to the leader's short whorls (15 cm round it and 15 more a metre down) - the branches growing in the field
    // shorten toward the top as the field does: a spruce's spire, not the stock cards' rounded head.
    void tree_apex()
    {
        TreeState& S = *tree;
        if (A.apex_cone <= 0.f || S.occ.empty())
            return;
        const auto at = [&S](int x, int y, int z) { return (size_t(y) * size_t(S.nz) + size_t(z)) * size_t(S.nx) + size_t(x); };
        int top = -1, base = S.ny;
        for (int y = 0; y < S.ny; ++y)
            for (int z = 0; z < S.nz; ++z)
                for (int x = 0; x < S.nx; ++x)
                    if (S.occ[at(x, y, z)] >= kCrownOcc)
                    {
                        top = std::max(top, y);
                        base = std::min(base, y);
                    }
        if (top < 0)
            return;
        // The apex's axis: the middle of the crown's top half metre (cells).
        float ax = 0.f, az = 0.f, w = 0.f;
        const int band = std::max(int(std::ceil(0.5f / S.cell)), 1);
        for (int y = std::max(top - band + 1, 0); y <= top; ++y)
            for (int z = 0; z < S.nz; ++z)
                for (int x = 0; x < S.nx; ++x)
                    if (const float o = S.occ[at(x, y, z)]; o >= kCrownOcc)
                    {
                        ax += (float(x) + 0.5f) * o;
                        az += (float(z) + 0.5f) * o;
                        w += o;
                    }
        ax /= std::max(w, 1e-6f);
        az /= std::max(w, 1e-6f);
        const float apex = float(top + 1), len = std::max(clampf(A.apex_cone, 0.f, 1.f) * float(top + 1 - base), 1.f);
        // The crown's radius where the cone starts (its widest cell there).
        const int y0 = std::clamp(int(std::floor(apex - len)), base, top);
        float r0 = 1.f;
        for (int z = 0; z < S.nz; ++z)
            for (int x = 0; x < S.nx; ++x)
                if (S.occ[at(x, y0, z)] >= kCrownOcc)
                    r0 = std::max(r0, std::hypot(float(x) + 0.5f - ax, float(z) + 0.5f - az));
        const float leader = std::max(A.apex_leader, 0.f) / S.cell;
        for (int y = y0; y <= top; ++y)
        {
            const float d = apex - (float(y) + 0.5f);
            float r = r0 * d / len;
            if (d < leader)
                r = std::min(r, (0.15f + 0.15f * d * S.cell) / S.cell);
            // (The leader's own column at the least.)
            r = std::max(r, 0.75f);
            for (int z = 0; z < S.nz; ++z)
                for (int x = 0; x < S.nx; ++x)
                    if (std::hypot(float(x) + 0.5f - ax, float(z) + 0.5f - az) > r + 0.25f)
                        S.occ[at(x, y, z)] = 0.f;
        }
    }

    // A tree's leaf-out and fall orders as their quantiles by leaf area: the season keys' leaf_out and fallen are shares
    // of the leaves (the shaders compare each element's order with them), the orders sums of their height, shade and
    // own terms (a birch's fall order spanned 0.30 to 0.86: a third of its leaves down showed three per cent gone).
    void tree_order_quantiles()
    {
        if (T.leaves.empty())
            return;
        std::vector<uint32_t> idx(T.leaves.size());
        double total = 0.0;
        for (uint32_t i = 0; i < idx.size(); ++i)
        {
            idx[i] = i;
            total += std::max(T.leaves[i].area, 1e-9f);
        }
        for (const bool fall : {false, true})
        {
            const auto order = [this, fall](uint32_t i) { return fall ? T.leaves[i].fall : T.leaves[i].rank; };
            std::stable_sort(idx.begin(), idx.end(), [&order](uint32_t a, uint32_t b) { return order(a) < order(b); });
            double below = 0.0;
            for (const uint32_t i : idx)
            {
                const double a = std::max(T.leaves[i].area, 1e-9f);
                (fall ? T.leaves[i].fall : T.leaves[i].rank) = float((below + 0.5 * a) / total);
                below += a;
            }
        }
    }

    void bounds()
    {
        V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        auto grow_box = [&lo, &hi](V3 p, float r) {
            lo = v3(std::min(lo.x, p.x - r), std::min(lo.y, p.y - r), std::min(lo.z, p.z - r));
            hi = v3(std::max(hi.x, p.x + r), std::max(hi.y, p.y + r), std::max(hi.z, p.z + r));
        };
        for (const Segment& g : T.segments)
        {
            grow_box(g.a, g.ra);
            grow_box(g.b, g.rb);
        }
        T.leaf_area = 0.f;
        for (const Leaf& f : T.leaves)
        {
            grow_box(f.p + f.dir * f.len, 0.5f * f.wid);
            T.leaf_area += f.area;
        }
        for (const Bloom& b : T.blooms)
            grow_box(b.p + b.dir * b.size, 0.5f * b.size);
        T.bmin = lo;
        T.bmax = hi;
        T.height = hi.y;
        T.width = std::max(hi.x - lo.x, hi.z - lo.z);
    }
};
} // namespace

std::vector<uint32_t> even_order(const std::vector<V3>& p, const std::vector<float>& pri, uint32_t salt)
{
    const size_t n = p.size();
    std::vector<uint32_t> order(n);
    for (uint32_t i = 0; i < n; ++i)
        order[i] = i;
    if (n < 2)
        return order;
    V3 lo = p[0], hi = p[0];
    for (const V3& q : p)
    {
        lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
        hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
    }
    const float vol = std::max(hi.x - lo.x, 0.05f) * std::max(hi.y - lo.y, 0.05f) * std::max(hi.z - lo.z, 0.05f);
    const float inv = 1.f / clampf(std::cbrt(vol * 8.f / float(n)), 0.05f, 8.f);
    const auto at = [inv](float v, float o) { return uint64_t(clampf((v - o) * inv, 0.f, 2097151.f)); };
    std::vector<uint64_t> cell(n);
    for (size_t i = 0; i < n; ++i)
        cell[i] = (at(p[i].x, lo.x) << 42) | (at(p[i].y, lo.y) << 21) | at(p[i].z, lo.z);
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return cell[a] != cell[b] ? cell[a] < cell[b] : (pri[a] != pri[b] ? pri[a] > pri[b] : a < b);
    });
    std::vector<float> key(n);
    for (size_t a = 0; a < n;)
    {
        size_t b = a + 1;
        while (b < n && cell[order[b]] == cell[order[a]])
            ++b;
        const float step = 1.f / float(b - a);
        for (size_t r = a; r < b; ++r)
        {
            uint32_t h = (order[r] + salt) * 0x9E3779B1u;
            h ^= h >> 15;
            h *= 0x85EBCA77u;
            h ^= h >> 13;
            key[order[r]] = (float(r - a) + float(h >> 8) * (1.f / 16777216.f)) * step;
        }
        a = b;
    }
    std::sort(order.begin(), order.end(), [&key](uint32_t a, uint32_t b) { return key[a] != key[b] ? key[a] < key[b] : a < b; });
    return order;
}

float envelope_radius(const Arch& a, float y, float h, float rw)
{
    const float v = std::min(std::max(y / std::max(h, 0.05f), 0.f), 1.f);
    const float rb = rw * a.env_base;
    switch (a.envelope)
    {
    case envVase:
        return lerpf(rb, rw, std::pow(v, 0.6f)) * std::sqrt(std::max(1.f - std::pow(std::max(v - 0.75f, 0.f) / 0.25f, 2.f), 0.f));
    case envCone: return rw * std::pow(1.f - v, 0.9f) * std::min(1.f, v / 0.06f + 0.3f);
    case envColumn: return rw * std::sqrt(std::max(1.f - std::pow(2.f * v - 1.f, 6.f), 0.f)) * lerpf(1.f, 0.7f, v);
    case envDome: return rw * std::sqrt(std::max(1.f - v * v, 0.f));
    case envFountain:
        return rw * std::pow(std::max(std::sin(kPi * std::min(v / 0.85f, 1.f) * 0.5f + kPi * 0.25f), 0.f), 0.55f) *
            (v > 0.8f ? std::sqrt(std::max(1.f - (v - 0.8f) / 0.2f, 0.f)) : 1.f) + rb * (1.f - v);
    case envCushion: return rw * std::sqrt(std::max(1.f - v * v * v, 0.f));
    case envEllipsoid:
    default: return std::max(rw * std::sqrt(std::max(1.f - (2.f * v - 1.f) * (2.f * v - 1.f), 0.f)), rb * (1.f - v));
    }
}

void generate(const Arch& arch, float h, float w, uint32_t seed, Template& out)
{
    out = Template{};
    Builder b(arch, out, seed, std::max(h, 0.2f), std::max(w, 0.2f));
    b.stems();
    for (uint32_t l = 1; l <= std::min(arch.levels, 3u); ++l)
        b.children(l);
    b.prickles();
    b.wood_segments = uint32_t(out.segments.size());
    b.young_growth();
    const uint32_t filled_from = uint32_t(out.axes.size());
    b.fill();
    // (The thorns of the young growth on the filling shoots too.)
    if (arch.prickle_young > 0.f)
        b.prickles(filled_from);
    b.spurs();
    b.finish_leaves();
    b.sky_visibility();
    b.mechanics();
    b.bounds();
    b.clusters();
    b.blobs();
}

bool read_grown(const void* data, size_t bytes, GrownWood& out, const char** why)
{
    out = GrownWood{};
    const auto fail = [why](const char* reason) {
        if (why)
            *why = reason;
        return false;
    };
    const uint8_t* p = static_cast<const uint8_t*>(data);
    if (!p || bytes < 32 || std::memcmp(p, "DTGR", 4) != 0)
        return fail("not a DTGR file");
    const auto u32_at = [p](size_t at) {
        uint32_t v;
        std::memcpy(&v, p + at, 4);
        return v;
    };
    const auto f32_at = [p](size_t at) {
        float v;
        std::memcpy(&v, p + at, 4);
        return v;
    };
    const auto v3_at = [&f32_at](size_t at) { return v3(f32_at(at), f32_at(at + 4), f32_at(at + 8)); };
    // (Version 2 drew every leaf as a leaf and knew no roots: its files are refused, the trees stay stock.)
    if (u32_at(4) != 3)
        return fail("an unknown version");
    const uint64_t na = u32_at(8), np = u32_at(12), nl = u32_at(16);
    if (32 + 24 * na + 16 * np + 52 * nl != bytes)
        return fail("a size its counts do not give");
    if (na == 0 || na > 1000000 || np > 4000000 || nl > 4000000)
        return fail("no wood or too much of it");
    // (A tree a hundred metres from its root is no tree of a level.)
    static constexpr float lim = 100.f;
    const auto sane = [](V3 v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) && std::abs(v.x) < lim && std::abs(v.y) < lim &&
            std::abs(v.z) < lim;
    };
    size_t at = 32;
    out.axes.resize(size_t(na));
    for (uint32_t i = 0; i < na; ++i, at += 24)
    {
        GrownAxis& a = out.axes[i];
        a.parent = int32_t(u32_at(at));
        a.level = u32_at(at + 4);
        a.attach = f32_at(at + 8);
        a.first_point = u32_at(at + 12);
        a.n_points = u32_at(at + 16);
        a.flags = u32_at(at + 20);
        // (A parent precedes its child; a root, the trunk, is level 0.)
        const bool root = a.parent < 0;
        if ((root && (a.parent != -1 || a.level != 0)) || (!root && (uint32_t(a.parent) >= i || a.level < 1)) || a.level > 3 ||
            !std::isfinite(a.attach) || a.attach < 0.f || a.n_points < 2 || uint64_t(a.first_point) + a.n_points > np)
            return fail("an axis with a bad parent, level or point range");
    }
    if (out.axes[0].parent >= 0)
        return fail("no trunk first");
    out.points.resize(size_t(np));
    V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    const auto grow = [&lo, &hi](V3 q, float r) {
        lo = v3(std::min(lo.x, q.x - r), std::min(lo.y, q.y - r), std::min(lo.z, q.z - r));
        hi = v3(std::max(hi.x, q.x + r), std::max(hi.y, q.y + r), std::max(hi.z, q.z + r));
    };
    for (uint32_t i = 0; i < np; ++i, at += 16)
    {
        out.points[i] = {v3_at(at), f32_at(at + 12)};
        if (!sane(out.points[i].p) || !(out.points[i].r > 0.f && out.points[i].r < 2.f))
            return fail("a point out of reach or a bad radius");
        grow(out.points[i].p, out.points[i].r);
    }
    out.leaves.resize(size_t(nl));
    for (uint32_t i = 0; i < nl; ++i, at += 52)
    {
        GrownLeaf& f = out.leaves[i];
        f.p = v3_at(at);
        f.dir = v3_at(at + 12);
        f.side = v3_at(at + 24);
        f.len = f32_at(at + 36);
        f.wid = f32_at(at + 40);
        f.axis = u32_at(at + 44);
        f.s = f32_at(at + 48);
        if (!sane(f.p) || !sane(f.dir) || !sane(f.side) || std::abs(length(f.dir) - 1.f) > 0.01f || std::abs(length(f.side) - 1.f) > 0.01f ||
            !(f.len > 0.f && f.len < 1.f) || !(f.wid > 0.f && f.wid < 1.f) || f.axis >= na || !(f.s >= 0.f && f.s < 100.f))
            return fail("a leaf out of reach, of a bad size or on no axis");
        grow(f.p + f.dir * f.len, 0.5f * f.wid);
    }
    out.bmin = lo;
    out.bmax = hi;
    return true;
}

namespace
{
// A grown tree's trunk line by height: its first axis's points that climb (a bent one's that sink back are passed by).
std::vector<V3> trunk_line(const GrownWood& w)
{
    std::vector<V3> g;
    if (w.axes.empty())
        return g;
    const GrownAxis& T = w.axes[0];
    for (uint32_t k = 0; k < T.n_points; ++k)
        if (const V3 q = w.points[T.first_point + k].p; g.empty() || q.y > g.back().y + 1e-3f)
            g.push_back(q);
    return g;
}

// A line's place across at a height (y 0): its points' between them, its ends' past them.
V3 across(const V3* c, uint32_t m, float y)
{
    if (!m)
        return v3(0.f, 0.f, 0.f);
    if (y <= c[0].y)
        return v3(c[0].x, 0.f, c[0].z);
    for (uint32_t k = 0; k + 1 < m; ++k)
        if (y <= c[k + 1].y)
        {
            const float t = (y - c[k].y) / std::max(c[k + 1].y - c[k].y, 1e-4f);
            return v3(c[k].x + (c[k + 1].x - c[k].x) * t, 0.f, c[k].z + (c[k + 1].z - c[k].z) * t);
        }
    return v3(c[m - 1].x, 0.f, c[m - 1].z);
}

// The axes that carry the stem: the trunk and every leader that took it over - half its parent's thickness where it
// leaves it at least, climbing most of its length and past its parent's top.
std::vector<char> stem_axes(const GrownWood& w)
{
    std::vector<char> stem(w.axes.size(), 0);
    std::vector<float> top(w.axes.size(), -1e9f);
    for (size_t i = 0; i < w.axes.size(); ++i)
    {
        const GrownAxis& a = w.axes[i];
        for (uint32_t k = 0; k < a.n_points; ++k)
            top[i] = std::max(top[i], w.points[a.first_point + k].p.y);
        if (!i)
        {
            stem[i] = 1;
            continue;
        }
        if (a.parent < 0 || size_t(a.parent) >= i || !stem[size_t(a.parent)] || a.n_points < 2 || (a.flags & 3u))
            continue;
        const GrownAxis& p = w.axes[size_t(a.parent)];
        const GrownPoint& foot = w.points[a.first_point];
        float pr = 0.f, best = 1e30f;
        for (uint32_t k = 0; k < p.n_points; ++k)
        {
            const GrownPoint& q = w.points[p.first_point + k];
            if (const float dd = dot(q.p - foot.p, q.p - foot.p); dd < best)
            {
                best = dd;
                pr = q.r;
            }
        }
        const V3 rise = w.points[a.first_point + a.n_points - 1].p - foot.p;
        stem[i] = foot.r >= 0.5f * pr && rise.y > 0.7f * std::sqrt(dot(rise, rise)) && top[i] > top[size_t(a.parent)];
    }
    return stem;
}

// Each axis's limb: the axis off the stem it grows from (itself for a limb; -1 for the stem and the roots).
std::vector<int32_t> limbs_of(const GrownWood& w, const std::vector<char>& stem)
{
    std::vector<int32_t> limb(w.axes.size(), -1);
    for (size_t i = 0; i < w.axes.size(); ++i)
    {
        const GrownAxis& a = w.axes[i];
        if (stem[i] || (a.flags & 2u) || a.parent < 0 || size_t(a.parent) >= i)
            continue;
        limb[i] = stem[size_t(a.parent)] ? int32_t(i) : limb[size_t(a.parent)];
    }
    return limb;
}

// v turned about the unit axis by the angle of cosine c and sine s (Rodrigues).
V3 turned(V3 v, V3 axis, float c, float s) { return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1.f - c)); }
} // namespace

GrownCrown grown_crown(const GrownWood& w)
{
    GrownCrown c;
    c.top = w.bmax.y;
    if (w.leaves.empty())
        return c;
    std::vector<float> ys(w.leaves.size()), xs(w.leaves.size()), zs(w.leaves.size());
    for (size_t i = 0; i < w.leaves.size(); ++i)
    {
        const GrownLeaf& f = w.leaves[i];
        const V3 m = f.p + f.dir * (0.5f * f.len);
        ys[i] = m.y;
        xs[i] = m.x;
        zs[i] = m.z;
    }
    const auto at = [](std::vector<float>& v, size_t k) {
        std::nth_element(v.begin(), v.begin() + k, v.end());
        return v[k];
    };
    const size_t n = w.leaves.size(), lo = n / 200, hi = n - 1 - n / 200;
    c.base = at(ys, n / 33);
    const float sx = at(xs, hi) - at(xs, lo), sz = at(zs, hi) - at(zs, lo);
    c.radius = 0.5f * std::max(sx, sz);
    return c;
}

void fit_grown(GrownWood& w, const GrownFit& f)
{
    const GrownCrown c = f.crown.top > 0.f ? f.crown : grown_crown(w);
    const float H = std::max(c.top, 0.5f);
    const float Ht = f.height > 0.5f ? f.height : H, s0 = Ht / H;
    const std::vector<V3> g0 = trunk_line(w);
    const std::vector<char> stem = stem_axes(w);
    const std::vector<int32_t> limb = limbs_of(w, stem);
    // The crown takes the stock crown's base, top and span, the clear trunk under it the rest, neither past a third either
    // way of the tree's own scale: a crown drawn out further showed the gaps between its limbs, one squeezed its leaves
    // in clumps.
    const float b = clampf(c.base, 0.03f * H, 0.85f * H);
    float bt = f.crown_base > 0.f ? f.crown_base : b * s0;
    const float sv = clampf((Ht - bt) / std::max(H - b, 0.1f), 0.75f * s0, 1.35f * s0);
    bt = Ht - sv * (H - b);
    const float st = clampf(bt / b, 0.5f * s0, 1.6f * s0);
    const float sr = c.radius > 0.05f ? clampf((f.span > 0.f ? 0.5f * f.span : c.radius * s0) / c.radius, 0.75f * s0, 1.35f * s0)
                                      : s0;
    // (The height's scale eases from the trunk's to the crown's over a band round the crown's base: a limb that crosses it
    // does not bend.)
    const float d = 0.06f * H;
    const auto height = [=](float y) {
        if (y <= b - d)
            return st * y;
        if (y >= b + d)
            return st * y + (sv - st) * (y - b);
        const float u = (y - (b - d)) / (2.f * d);
        return st * y + (sv - st) * 2.f * d * (u * u * u - 0.5f * u * u * u * u);
    };
    // (Across, the crown takes the stock span and the wood under it the tree's own scale: the roots and the flare keep
    // the trunk's proportions.)
    const auto wide = [=](float y) {
        const float u = clampf((y - (b - d)) / (2.f * d), 0.f, 1.f);
        return s0 + (sr - s0) * u * u * (3.f - 2.f * u);
    };
    const auto warp = [&](V3 p) {
        const V3 a = across(g0.data(), uint32_t(g0.size()), p.y);
        const float k = wide(p.y);
        return v3(a.x * s0 + (p.x - a.x) * k, height(p.y), a.z * s0 + (p.z - a.z) * k);
    };
    for (GrownPoint& q : w.points)
    {
        q.p = warp(q.p);
        q.r *= s0;
    }
    for (GrownAxis& a : w.axes)
        a.attach *= s0;
    for (GrownLeaf& l : w.leaves)
    {
        l.p = warp(l.p);
        l.len *= s0;
        l.wid *= s0;
        l.s *= s0;
    }
    // A leaning stock tree's limbs turn about their feet to the world's vertical: grown in the open they would have
    // reached up for the light. Its stem keeps the stock line.
    if (const V3 up = normalize(f.up); up.y < 0.9999f)
    {
        const V3 ax = normalize(cross(v3(0.f, 1.f, 0.f), up), v3(1.f, 0.f, 0.f));
        const float cs = up.y, sn = std::sqrt(std::max(1.f - cs * cs, 0.f));
        std::vector<V3> foot(w.axes.size(), v3(0.f, 0.f, 0.f));
        for (size_t i = 0; i < w.axes.size(); ++i)
            if (limb[i] == int32_t(i) && w.axes[i].n_points)
                foot[i] = w.points[w.axes[i].first_point].p;
        for (size_t i = 0; i < w.axes.size(); ++i)
        {
            if (limb[i] < 0)
                continue;
            const V3 o = foot[size_t(limb[i])];
            const GrownAxis& a = w.axes[i];
            for (uint32_t k = 0; k < a.n_points; ++k)
            {
                GrownPoint& q = w.points[a.first_point + k];
                q.p = o + turned(q.p - o, ax, cs, sn);
            }
        }
        for (GrownLeaf& l : w.leaves)
        {
            if (l.axis >= limb.size() || limb[l.axis] < 0)
                continue;
            const V3 o = foot[size_t(limb[l.axis])];
            l.p = o + turned(l.p - o, ax, cs, sn);
            l.dir = turned(l.dir, ax, cs, sn);
            l.side = turned(l.side, ax, cs, sn);
        }
    }
    if (const std::vector<V3> g = trunk_line(w); f.trunk && f.n >= 2 && g.size() >= 2)
    {
        // (Over the lower of the two lines' tops every slice moves as that top does.)
        const float top = std::min(g.back().y, f.trunk[f.n - 1].y);
        const auto shift = [&](float y) {
            const float h = std::min(y, top);
            return across(f.trunk, f.n, h) - across(g.data(), uint32_t(g.size()), h);
        };
        // The stem follows the stock line slice by slice, its leaders too (a leader moved whole where it left the old stem
        // kinked the trunk there); a limb moves whole with the point it leaves the stem at (one moved by the slices of every
        // height it crossed took the stock trunk's kinks), its branches and leaves with it; a root with the stem's foot.
        std::vector<V3> by(w.axes.size(), v3(0.f, 0.f, 0.f));
        for (size_t i = 0; i < w.axes.size(); ++i)
            if (!stem[i] && w.axes[i].n_points)
                by[i] = limb[i] >= 0 && size_t(limb[i]) != i ? by[size_t(limb[i])] : shift(w.points[w.axes[i].first_point].p.y);
        for (size_t i = 0; i < w.axes.size(); ++i)
        {
            const GrownAxis& a = w.axes[i];
            for (uint32_t k = 0; k < a.n_points; ++k)
            {
                GrownPoint& q = w.points[a.first_point + k];
                q.p = q.p + (stem[i] ? shift(q.p.y) : by[i]);
            }
        }
        for (GrownLeaf& l : w.leaves)
            if (l.axis < w.axes.size())
                l.p = l.p + (stem[l.axis] ? shift(l.p.y) : by[l.axis]);
    }
    V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    const auto grow = [&lo, &hi](V3 q, float r) {
        lo = v3(std::min(lo.x, q.x - r), std::min(lo.y, q.y - r), std::min(lo.z, q.z - r));
        hi = v3(std::max(hi.x, q.x + r), std::max(hi.y, q.y + r), std::max(hi.z, q.z + r));
    };
    for (const GrownPoint& q : w.points)
        grow(q.p, q.r);
    for (const GrownLeaf& l : w.leaves)
        grow(l.p + l.dir * l.len, 0.5f * l.wid);
    w.bmin = lo;
    w.bmax = hi;
}

void generate_grown(const Arch& arch_in, const GrownWood& wood, uint32_t seed, uint32_t elem_cap, Template& out)
{
    out = Template{};
    out.tree = true;
    Arch arch = arch_in;
    // A conifer's cones at its shoot tips where the data gives no flowers.
    if (arch.bloom_share <= 0.f && arch.cone_share > 0.f && arch.cone_len > 0.f)
    {
        arch.bloom_place = bpTip;
        arch.bloom_share = arch.cone_share;
        arch.bloom_size = arch.fruit_size = arch.cone_len;
        arch.bloom_droop = arch.cone_droop;
    }
    // The crown's grid: the leaf area per cell of half a metre as a cover (the light inside the crown, its seasonal
    // order).
    const float fill = arch.leaf_cards > 0.f ? arch.leaf_cards : kBladeFill;
    CrownGrid crown;
    crown.bmin = wood.bmin;
    crown.bmax = wood.bmax;
    {
        constexpr float cell = 0.5f;
        const V3 ext = wood.bmax - wood.bmin;
        crown.cell = cell;
        crown.origin = wood.bmin;
        crown.nx = uint32_t(std::clamp(int(std::ceil(ext.x / cell)), 1, 256));
        crown.ny = uint32_t(std::clamp(int(std::ceil(ext.y / cell)), 1, 256));
        crown.nz = uint32_t(std::clamp(int(std::ceil(ext.z / cell)), 1, 256));
        std::vector<float> area(size_t(crown.nx) * crown.ny * crown.nz, 0.f);
        for (const GrownLeaf& f : wood.leaves)
        {
            const V3 q = (f.p + f.dir * (0.5f * f.len) - wood.bmin) * (1.f / cell);
            const int x = std::clamp(int(q.x), 0, int(crown.nx) - 1), y = std::clamp(int(q.y), 0, int(crown.ny) - 1),
                      z = std::clamp(int(q.z), 0, int(crown.nz) - 1);
            area[(size_t(y) * crown.nz + size_t(z)) * crown.nx + size_t(x)] += f.len * f.wid * fill;
        }
        crown.grid.resize(area.size());
        for (size_t i = 0; i < area.size(); ++i)
            crown.grid[i] = uint8_t(std::lround(255.f * (1.f - std::exp(-area[i] / (cell * cell)))));
    }
    TreeState ts;
    ts.S = &crown;
    const V3 ext = wood.bmax - wood.bmin;
    Builder b(arch, out, seed, std::max(wood.bmax.y, 1.f), std::max(std::max(ext.x, ext.z), 0.5f));
    b.tree = &ts;
    b.tree_crown();
    // The template's axis of each of the file's (every axis follows its parent).
    std::vector<int32_t> map(wood.axes.size(), -1);
    for (uint32_t i = 0; i < wood.axes.size(); ++i)
    {
        const GrownAxis& G = wood.axes[i];
        const int32_t parent = G.parent < 0 ? -1 : map[size_t(G.parent)];
        if (G.parent >= 0 && parent < 0)
            continue;
        map[i] = int32_t(out.axes.size());
        Axis ax;
        ax.parent = parent;
        ax.attach = parent < 0 ? 0.f : std::min(G.attach, out.axes[size_t(parent)].length);
        ax.level = G.level;
        ax.dead = (G.flags & 1u) != 0;
        ax.leafless = (G.flags & 3u) != 0;
        ax.first_seg = uint32_t(out.segments.size());
        const GrownPoint* P = wood.points.data() + G.first_point;
        float s = 0.f;
        for (uint32_t k = 0; k + 1 < G.n_points; ++k)
        {
            Segment g;
            g.a = P[k].p;
            g.b = P[k + 1].p;
            g.ra = P[k].r;
            g.rb = std::min(P[k + 1].r, P[k].r);
            g.axis = uint32_t(out.axes.size());
            g.s0 = s;
            s += length(g.b - g.a);
            out.segments.push_back(g);
        }
        ax.segs = uint32_t(out.segments.size()) - ax.first_seg;
        ax.base = P[0].p;
        ax.dir = normalize(P[1].p - P[0].p, kUp);
        ax.length = std::max(s, 0.01f);
        ax.r_base = P[0].r;
        ax.r_tip = P[G.n_points - 1].r;
        out.axes.push_back(ax);
    }
    b.wood_segments = uint32_t(out.segments.size());
    // The leaves as they grew, each its seasonal order from its place in the crown (over the cap they go alike
    // from every part of it).
    out.leaves.reserve(wood.leaves.size());
    for (const GrownLeaf& g : wood.leaves)
    {
        const int32_t axis = map[g.axis];
        if (axis < 0)
            continue;
        const Order o = b.tree_order(g.p + g.dir * (0.5f * g.len));
        Leaf f;
        f.p = g.p;
        f.dir = g.dir;
        f.side = g.side;
        f.len = g.len;
        f.wid = g.wid;
        f.area = g.len * g.wid * fill;
        f.axis = uint32_t(axis);
        f.s = std::min(g.s, out.axes[size_t(axis)].length);
        f.rank = o.rank;
        f.fall = o.fall;
        f.light = o.light;
        out.leaves.push_back(f);
    }
    b.grown_blooms();
    b.leaf_cap = std::max(elem_cap, 1000u);
    b.finish_leaves();
    b.tree_order_quantiles();
    b.sky_visibility();
    b.mechanics();
    b.bounds();
    b.clusters();
    b.blobs();
}

namespace
{
// Up to n numbers of a comma separated list.
int parse_floats(const char* s, float* v, int n)
{
    int k = 0;
    while (s && *s && k < n)
    {
        char* end = nullptr;
        const float f = std::strtof(s, &end);
        if (end == s)
        {
            ++s;
            continue;
        }
        v[k++] = f;
        s = end;
    }
    return k;
}

bool set_pair(float (&d)[2], const float* v, int n)
{
    d[0] = v[0];
    d[1] = n > 1 ? v[1] : v[0];
    return true;
}

bool set_level(Level& L, std::string_view k, const float* v, int n)
{
    const std::pair<std::string_view, float*> scalars[] = {{"density", &L.density}, {"start", &L.start}, {"end", &L.end},
        {"phyllo", &L.phyllo}, {"per_node", &L.per_node}, {"len_jitter", &L.len_jitter}, {"up", &L.up},
        {"outward", &L.outward}, {"wobble", &L.wobble}, {"radius", &L.radius}, {"seg_len", &L.seg_len},
        {"min_len", &L.min_len}};
    for (const auto& [name, dst] : scalars)
        if (k == name)
            return *dst = v[0], true;
    if (k == "angle")
        return set_pair(L.angle, v, n);
    if (k == "len")
        return set_pair(L.len, v, n);
    return false;
}
} // namespace

bool arch_set(Arch& a, const char* key, const char* value)
{
    const std::string_view k = key ? key : "";
    const std::string_view s = value ? value : "";
    // Named values.
    if (k == "envelope")
    {
        static constexpr std::string_view names[envCount] = {"ellipsoid", "vase", "cone", "column", "dome", "fountain", "cushion"};
        for (uint32_t i = 0; i < envCount; ++i)
            if (s.find(names[i]) != std::string_view::npos)
                return a.envelope = Envelope(i), true;
        a.envelope = Envelope(std::min<uint32_t>(uint32_t(std::atoi(value)), envCount - 1));
        return true;
    }
    if (k == "leaf_kind")
    {
        a.leaf_kind = s.find("compound") != std::string_view::npos ? lkCompound
            : s.find("needle") != std::string_view::npos           ? lkNeedles
            : s.find("spray") != std::string_view::npos            ? lkSpray
                                                                   : lkSimple;
        return true;
    }
    if (k == "bloom_place")
    {
        a.bloom_place = s.find("axil") != std::string_view::npos ? bpAxil
            : s.find("old") != std::string_view::npos           ? bpOldWood
                                                                : bpTip;
        return true;
    }
    float v[4]{};
    const int n = parse_floats(value, v, 4);
    if (n < 1)
        return false;
    // The branching levels: l1_ .. l3_.
    if (k.size() > 3 && k[0] == 'l' && k[1] >= '1' && k[1] <= '3' && k[2] == '_')
        return set_level(a.level[k[1] - '1'], k.substr(3), v, n);
    const std::pair<std::string_view, float*> scalars[] = {{"href", &a.href}, {"env_base", &a.env_base},
        {"root_r", &a.root_r}, {"stem_up", &a.stem_up}, {"stem_arch", &a.stem_arch}, {"stem_wobble", &a.stem_wobble},
        {"stem_radius", &a.stem_radius}, {"stem_seg", &a.stem_seg}, {"whorl_step", &a.whorl_step},
        {"shoot_len", &a.shoot_len}, {"lai", &a.lai}, {"fill_shell", &a.fill_shell}, {"fill_clump", &a.fill_clump},
        {"fill_up", &a.fill_up}, {"fill_from", &a.fill_from}, {"spur_share", &a.spur_share}, {"spray_len", &a.spray_len},
        {"leaf_cards", &a.leaf_cards},
        {"leaf_spacing", &a.leaf_spacing},
        {"leaf_per_node", &a.leaf_per_node}, {"leaf_phyllo", &a.leaf_phyllo}, {"leaf_flat", &a.leaf_flat},
        {"leaf_droop", &a.leaf_droop}, {"petiole", &a.petiole}, {"tip_shrink", &a.tip_shrink},
        {"leaflets", &a.leaflets}, {"rachis", &a.rachis}, {"leaflet_angle", &a.leaflet_angle},
        {"needle_len", &a.needle_len}, {"bloom_share", &a.bloom_share}, {"bloom_size", &a.bloom_size},
        {"bloom_droop", &a.bloom_droop}, {"fruit_size", &a.fruit_size}, {"catkin_share", &a.catkin_share},
        {"catkin_len", &a.catkin_len}, {"catkin_droop", &a.catkin_droop}, {"sag", &a.sag},
        {"prickle_spacing", &a.prickle_spacing}, {"prickle_len", &a.prickle_len}, {"prickle_hook", &a.prickle_hook},
        {"prickle_base", &a.prickle_base}, {"prickle_young", &a.prickle_young}, {"zig", &a.zig}};
    for (const auto& [name, dst] : scalars)
        if (k == name)
            return *dst = v[0], true;
    const std::pair<std::string_view, float (*)[2]> pairs[] = {{"stems", &a.stems}, {"stem_spread", &a.stem_spread},
        {"stem_len", &a.stem_len}, {"fill_len", &a.fill_len}, {"spur_leaves", &a.spur_leaves}, {"leaf_angle", &a.leaf_angle},
        {"leaf_len", &a.leaf_len}, {"leaf_wid", &a.leaf_wid}};
    for (const auto& [name, dst] : pairs)
        if (k == name)
            return set_pair(*dst, v, n);
    if (k == "leader")
        return a.leader = uint32_t(v[0]), true;
    if (k == "levels")
        return a.levels = uint32_t(clampf(v[0], 0.f, 3.f)), true;
    if (k == "max_leaves")
        return a.max_leaves = uint32_t(std::max(v[0], 0.f)), a.max_leaves_set = true, true;
    // The trees' keys (generate_grown). (cone_size: cone_len's other name.)
    const std::pair<std::string_view, float*> tree_scalars[] = {{"cone_share", &a.cone_share}, {"cone_len", &a.cone_len},
        {"cone_size", &a.cone_len}, {"cone_droop", &a.cone_droop},
        {"apex_cone", &a.apex_cone}, {"apex_leader", &a.apex_leader}};
    for (const auto& [name, dst] : tree_scalars)
        if (k == name)
            return *dst = v[0], true;
    if (k == "autumn_order")
        return set_pair(a.autumn_order, v, n);
    // (autumn_inside: autumn_order's shade weight alone, 1 the inner leaves first, 0 the outer ones.)
    if (k == "autumn_inside")
        return a.autumn_order[1] = v[0] > 0.5f ? 0.5f : -0.5f, true;
    return false;
}
} // namespace da_shrub
