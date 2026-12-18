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
#include <string_view>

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
    // The most leaf elements (the species' max_leaves).
    uint32_t leaf_cap = 0;
    // The vertical the axes grow toward.
    V3 vert = kUp;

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
        if (p.y < -0.05f || p.y > H * (1.f + margin))
            return false;
        return std::sqrt(p.x * p.x + p.z * p.z) <= env_at(p) * (1.f + margin) + 1e-3f;
    }

    // Free length from p along d before the envelope.
    float free_length(V3 p, V3 d, float want) const
    {
        const float step = std::max(0.02f * H, 0.01f);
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
        const float outer = clampf(std::sqrt(p.x * p.x + p.z * p.z) / std::max(env_at(p), 0.05f), 0.f, 1.f);
        const float upper = clampf(p.y / std::max(H, 0.1f), 0.f, 1.f);
        return clampf(0.12f + 0.88f * (0.6f * outer * outer + 0.4f * upper), 0.f, 1.f);
    }

    // The lower crown unfolds first (sheltered and warmer); the lit outer leaves colour and fall first.
    Order order_at(V3 p)
    {
        const float lit = light_at(p);
        const float upper = clampf(p.y / std::max(H, 0.1f), 0.f, 1.f);
        return {clampf(0.65f * rng.u01() + 0.35f * upper, 0.f, 1.f), clampf(0.6f * rng.u01() + 0.4f * (1.f - lit), 0.f, 1.f),
            lit};
    }

    // The point, tangent and radius of an axis at arclength s.
    void sample(const Axis& ax, float s, V3& p, V3& t, float& r) const
    {
        // (An axis without segments keeps its base.)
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
            if (q.y < 0.02f && (level > 0 || k > 0))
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

    // Over the cap the least lit leaves go; then the leaves and blooms sorted by axis and arclength (the clusters take a shoot's stretches in order).
    void finish_leaves()
    {
        if (T.leaves.size() > leaf_cap)
        {
            std::vector<std::pair<float, uint32_t>> order(T.leaves.size());
            for (uint32_t i = 0; i < T.leaves.size(); ++i)
                order[i] = {T.leaves[i].light + 0.2f * rng.u01(), i};
            std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            std::vector<Leaf> kept(leaf_cap);
            for (uint32_t i = 0; i < leaf_cap; ++i)
                kept[i] = T.leaves[order[i].second];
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
        const float extent = std::max(hi[0] - lo[0], std::max(hi[1] - lo[1], hi[2] - lo[2]));
        const float cell = std::max(extent / 16.f, 0.04f);
        int n[3];
        float o[3];
        for (int a = 0; a < 3; ++a)
        {
            n[a] = int(std::ceil((hi[a] - lo[a]) / cell)) + 4; // at most 21: the cell is a sixteenth of the extent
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
        const float cell = clampf(0.1f * std::sqrt(RW * H) + 0.18f, 0.25f, 0.55f);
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
        const uint32_t k = uint32_t(clampf(std::round(T.leaf_area / 0.15f), 6.f, 64.f));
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
        {"leaf_spacing", &a.leaf_spacing},
        {"leaf_per_node", &a.leaf_per_node}, {"leaf_phyllo", &a.leaf_phyllo}, {"leaf_flat", &a.leaf_flat},
        {"leaf_droop", &a.leaf_droop}, {"petiole", &a.petiole}, {"tip_shrink", &a.tip_shrink},
        {"leaflets", &a.leaflets}, {"rachis", &a.rachis}, {"leaflet_angle", &a.leaflet_angle},
        {"needle_len", &a.needle_len}, {"bloom_share", &a.bloom_share}, {"bloom_size", &a.bloom_size}, {"bloom_from", &a.bloom_from},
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
        return a.max_leaves = uint32_t(std::max(v[0], 0.f)), true;
    // The trees' season order (da_trees.cpp, a SpeedTree model's leaves).
    if (k == "autumn_order")
        return set_pair(a.autumn_order, v, n);
    // (autumn_inside: autumn_order's shade weight alone, 1 the inner leaves first, 0 the outer ones.)
    if (k == "autumn_inside")
        return a.autumn_order[1] = v[0] > 0.5f ? 0.5f : -0.5f, true;
    return false;
}
} // namespace da_shrub
