// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "LoopSeam.h"
#include "Motion.hpp"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <emmintrin.h>

namespace anim_loop
{
namespace
{
using V3 = std::array<double, 3>;
using Series = xr_vector<V3>;

// configs\engine\motion_loops.ltx
struct SeamRules
{
    u32 least_frames;
    double least_kink, kink_share;
    double gap_most, open_most, rests_under;
    double floor_turn, floor_place;
    double curve_most, curve_of_seam;
    float parts_most;

    float window_share;
    s32 window_least, window_most;
    xr_vector<double> smoothings;

    u32 foretold_from, order_share, order_least, order_most;
    double foretold_within, strays_most;

    void Read(const Tuning::Section& in)
    {
        const auto read = [&in](double& value, const pcstr key, const double least = 0., const double most = dbl_max) {
            std::array<double, 1> one{};
            in(one, key, least, most);
            value = one[0];
        };
        in(least_frames, "least_frames", 4);
        read(least_kink, "least_kink");
        read(kink_share, "kink_share", 0., 1.);
        read(gap_most, "gap_most");
        read(open_most, "open_most");
        read(rests_under, "rests_under");
        read(floor_turn, "floor_turn", 1e-9);
        read(floor_place, "floor_place", 1e-9);
        read(curve_most, "curve_most");
        read(curve_of_seam, "curve_of_seam");
        in(parts_most, "parts_most");

        in(window_share, "window_share", 0.f, 1.f);
        in(window_least, "window_least", 3);
        in(window_most, "window_most", window_least);
        in(smoothings, "smoothings");
        for (double& by : smoothings)
            by = std::max(by, 0.);

        in(order_share, "order_share", 2);
        in(order_least, "order_least", 1);
        in(order_most, "order_most", order_least);
        in(foretold_from, "foretold_from", 2 * order_least);
        read(foretold_within, "foretold_within");
        read(strays_most, "strays_most");
    }
};
const Tuning::Table<SeamRules> g_seam{"engine_motion_loops"};

double norm(const V3& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// Hamilton product and friends on (x, y, z, w); only ever used in matched pairs here, so the
// handedness of the engine's own quaternion code does not matter.
using Q4 = std::array<double, 4>;
Q4 qmul(const Q4& a, const Q4& b)
{
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
        a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Q4 qconj(const Q4& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Q4 qnorm(Q4 q)
{
    const double n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (double& c : q)
        c /= n > 0.0 ? n : 1.0;
    return q;
}
V3 qlog(Q4 q)
{
    if (q[3] < 0.0)
        for (double& c : q)
            c = -c;
    const double s = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    if (s < 1e-12)
        return {2.0 * q[0], 2.0 * q[1], 2.0 * q[2]};
    const double k = 2.0 * std::atan2(s, q[3]) / s;
    return {q[0] * k, q[1] * k, q[2] * k};
}
Q4 qexp(const V3& r)
{
    const double a = norm(r);
    if (a < 1e-12)
        return qnorm({r[0] * 0.5, r[1] * 0.5, r[2] * 0.5, 1.0});
    const double k = std::sin(a * 0.5) / a;
    return {r[0] * k, r[1] * k, r[2] * k, std::cos(a * 0.5)};
}
Q4 to_q4(const CKeyQR& k) { return qnorm({k.x * KEY_QuantI, k.y * KEY_QuantI, k.z * KEY_QuantI, k.w * KEY_QuantI}); }
CKeyQR to_key(const Q4& q)
{
    const auto c = [](double v) { return s16(clampr(iFloor(float(v * KEY_Quant) + 0.5f), -32767, 32767)); };
    return {c(q[0]), c(q[1]), c(q[2]), c(q[3])};
}

V3 second_diff(const Series& y, u32 i)
{
    const u32 n = u32(y.size());
    const V3& a = y[(i + n - 1) % n];
    const V3& b = y[i];
    const V3& c = y[(i + 1) % n];
    return {c[0] - 2.0 * b[0] + a[0], c[1] - 2.0 * b[1] + a[1], c[2] - 2.0 * b[2] + a[2]};
}

// The clip's own curvature (90th percentile away from the seam) and the seam's.
struct Kink
{
    double seam{}, own{};
    double ratio() const { return seam / own; }
};
Kink kink(const Series& y, double floor)
{
    const u32 n = u32(y.size());
    xr_vector<double> inner;
    inner.reserve(n);
    for (u32 i = 3; i + 3 < n; ++i)
        inner.push_back(norm(second_diff(y, i)));
    double own = floor;
    if (!inner.empty())
    {
        const size_t at = size_t(double(inner.size() - 1) * g_seam->kink_share);
        std::nth_element(inner.begin(), inner.begin() + at, inner.end());
        own = std::max(own, inner[at]);
    }
    return {std::max(norm(second_diff(y, 0)), norm(second_diff(y, n - 1))), own};
}

double swing(const Series& y)
{
    double s = 0.0;
    for (u32 c = 0; c < 3; ++c)
    {
        double lo = y[0][c], hi = y[0][c];
        for (const V3& v : y)
            lo = std::min(lo, v[c]), hi = std::max(hi, v[c]);
        s = std::max(s, hi - lo);
    }
    return s;
}

double gap(const Series& y)
{
    const V3& a = y.front();
    const V3& b = y.back();
    return norm({a[0] - b[0], a[1] - b[1], a[2] - b[2]});
}

// Burg's method: x[t] ~ sum coef[j] * x[t-1-j] for a mean-removed series.
xr_vector<double> burg(const xr_vector<double>& x, u32 order)
{
    const size_t n = x.size();
    xr_vector<double> f(x), b(x), a, next;
    a.reserve(order);
    next.reserve(order);
    for (u32 k = 0; k < order; ++k)
    {
        double num = 0.0, den = 0.0;
        for (size_t t = k + 1; t < n; ++t)
        {
            num += f[t] * b[t - 1];
            den += f[t] * f[t] + b[t - 1] * b[t - 1];
        }
        if (den < 1e-30)
            break;
        const double kr = -2.0 * num / den;
        next.resize(a.size() + 1);
        for (size_t j = 0; j < a.size(); ++j)
            next[j] = a[j] + kr * a[a.size() - 1 - j];
        next[a.size()] = kr;
        a.swap(next);
        for (size_t t = n - 1; t > k; --t)
        {
            const double ft = f[t], bt = b[t - 1];
            f[t] = ft + kr * bt;
            b[t] = bt + kr * ft;
        }
    }
    for (double& c : a)
        c = -c;
    return a;
}

double lpc_step(const xr_vector<double>& h, size_t end, const xr_vector<double>& coef)
{
    double v = 0.0;
    for (size_t j = 0; j < coef.size(); ++j)
        v += coef[j] * h[end - 1 - j];
    return v;
}

// The least squares of a parabola (a line with `dim` 2) through `count` samples a frame apart, the last at zero: where the
// samples lie never changes, and so the elimination of the normal equations is done once and only its right side is left.
struct Fit
{
    static constexpr size_t most = 6; // samples

    int dim{};
    int pivot[3]{};
    double factor[3][3]{}; // [i][j]: how much of row i goes off row j
    double diagonal[3]{}; // zero: the points do not hold it

    constexpr Fit() = default;
    constexpr Fit(size_t count, int wanted) : dim(count < 4 ? 2 : wanted) // a line when the points cannot hold a parabola
    {
        const auto size = [](double v) { return v < 0.0 ? -v : v; };
        double s[5]{};
        for (size_t i = 0; i < count; ++i)
        {
            double p = 1.0;
            for (int k = 0; k < 5; ++k, p *= -double(count - 1 - i))
                s[k] += p;
        }
        double m[3][3] = {{s[0], s[1], s[2]}, {s[1], s[2], s[3]}, {s[2], s[3], s[4]}};
        for (int i = 0; i < dim; ++i)
        {
            pivot[i] = i;
            for (int j = i + 1; j < dim; ++j)
                if (size(m[j][i]) > size(m[pivot[i]][i]))
                    pivot[i] = j;
            for (int k = 0; k < 3; ++k)
            {
                const double held = m[i][k];
                m[i][k] = m[pivot[i]][k];
                m[pivot[i]][k] = held;
            }
            if (size(m[i][i]) < 1e-18)
                continue;
            for (int j = 0; j < dim; ++j)
            {
                if (j == i)
                    continue;
                factor[i][j] = m[j][i] / m[i][i];
                for (int k = 0; k < 3; ++k)
                    m[j][k] -= factor[i][j] * m[i][k];
            }
        }
        for (int i = 0; i < dim; ++i)
            diagonal[i] = size(m[i][i]) < 1e-18 ? 0.0 : m[i][i];
    }
};
struct Fits
{
    Fit of[Fit::most + 1][2]; // by the samples and by whether it is a parabola
    constexpr Fits()
    {
        for (size_t count = 1; count <= Fit::most; ++count)
            for (int dim : {2, 3})
                of[count][dim == 3] = Fit(count, dim);
    }
};
constexpr Fits fits;

// A parabola (a line with dim 2) through the last few samples, carried `steps` frames on.
void parabola(const double* y, size_t end, u32 steps, double* out, int dim = 3)
{
    const size_t ctx = std::min(Fit::most, end);
    const Fit& fit = fits.of[ctx][dim == 3];
    double r[3]{};
    for (size_t i = 0; i < ctx; ++i)
    {
        const double t = -double(ctx - 1 - i);
        const double v = y[end - ctx + i];
        r[0] += v;
        r[1] += v * t;
        r[2] += v * (t * t);
    }
    for (int i = 0; i < fit.dim; ++i)
    {
        std::swap(r[i], r[fit.pivot[i]]);
        for (int j = 0; j < fit.dim; ++j)
            if (j != i)
                r[j] -= fit.factor[i][j] * r[i];
    }
    double c[3]{};
    for (int i = 0; i < fit.dim; ++i)
        c[i] = fit.diagonal[i] == 0.0 ? 0.0 : r[i] / fit.diagonal[i];
    for (u32 k = 1; k <= steps; ++k)
    {
        const double t = double(k);
        out[k - 1] = c[0] + c[1] * t + c[2] * t * t;
    }
}

// One channel's continuations: `fwd` the W frames after the end, `bwd` the W frames before the start.
void continuations(const xr_vector<double>& y, u32 W, double* fwd, double* bwd)
{
    const size_t P = y.size();
    double mean = 0.0, lo = y[0], hi = y[0];
    for (double v : y)
        mean += v, lo = std::min(lo, v), hi = std::max(hi, v);
    mean /= double(P);
    const double range = hi - lo;
    const SeamRules& rules = *g_seam;
    const double strays_most = rules.strays_most;
    xr_vector<double> rev(y.rbegin(), y.rend());

    bool lpc = false;
    if (P >= rules.foretold_from && range > 1e-9)
    {
        const u32 order = u32(clampr<size_t>(P / rules.order_share, rules.order_least, rules.order_most));
        xr_vector<double> x(P);
        for (size_t i = 0; i < P; ++i)
            x[i] = y[i] - mean;
        const xr_vector<double> coef = burg(x, order);
        if (!coef.empty())
        {
            // Trust the clip's own dynamics only where they predict it at least nearly as well as a
            // parabola does.
            double e_lpc = 0.0, e_par = 0.0;
            for (size_t t = std::max<size_t>(coef.size(), 4); t < P; ++t)
            {
                const double a = x[t] - lpc_step(x, t, coef);
                double p;
                parabola(x.data(), t, 1, &p);
                const double b = x[t] - p;
                e_lpc += a * a;
                e_par += b * b;
            }
            if (e_lpc <= rules.foretold_within * e_par)
            {
                xr_vector<double> h, hr;
                h.reserve(P + W);
                hr.reserve(P + W);
                h.assign(x.begin(), x.end());
                hr.assign(x.rbegin(), x.rend());
                lpc = true;
                for (u32 k = 0; k < W && lpc; ++k)
                {
                    const double f = lpc_step(h, h.size(), coef);
                    const double b = lpc_step(hr, hr.size(), coef);
                    h.push_back(f);
                    hr.push_back(b);
                    fwd[k] = f + mean;
                    bwd[W - 1 - k] = b + mean;
                    lpc = std::abs(f) < strays_most * range && std::abs(b) < strays_most * range;
                }
            }
        }
    }
    if (!lpc)
    {
        // a parabola carried a window on can run far off: then a line, and the clip's band at most
        const double lo_band = mean - strays_most * range, hi_band = mean + strays_most * range;
        const auto within = [&](const double* v) {
            for (u32 k = 0; k < W; ++k)
                if (v[k] < lo_band || v[k] > hi_band)
                    return false;
            return true;
        };
        xr_vector<double> back(W);
        for (int dim : {3, 2})
        {
            parabola(y.data(), P, W, fwd, dim);
            parabola(rev.data(), P, W, back.data(), dim);
            if (within(fwd) && within(back.data()))
                break;
        }
        for (u32 k = 0; k < W; ++k)
        {
            fwd[k] = clampr(fwd[k], lo_band, hi_band);
            bwd[W - 1 - k] = clampr(back[k], lo_band, hi_band);
        }
    }
}

// A one-shot marked as a cycle rests at one end and moves at the other; a loop moves on both
// sides of its seam, a hold there (an export plateau) aside. Speeds are taken where the motion
// leaves the hold on either side; the seam step itself (the jump being judged) counts for neither.
bool rests_on_one_side(const Series& y, double floor)
{
    const u32 P = u32(y.size());
    const auto step = [&](u32 i) {
        const V3& a = y[i];
        const V3& b = y[(i + 1) % P];
        return norm({b[0] - a[0], b[1] - a[1], b[2] - a[2]});
    };
    u32 back = P - 2, fwd = 0;
    while (back > P / 2 && step(back) <= floor)
        --back;
    while (fwd < P / 2 && step(fwd) <= floor)
        ++fwd;
    const double v_in = step(back), v_out = step(fwd);
    return std::min(v_in, v_out) < g_seam->rests_under * std::max(v_in, v_out) || std::max(v_in, v_out) <= floor;
}

double smootherstep(double u)
{
    u = clampr(u, 0.0, 1.0);
    return u * u * u * (u * (u * 6.0 - 15.0) + 10.0);
}

// Solves a system of at most 30 unknowns with partial pivoting for the three right sides at once. Of a row only the two
// places on either side of the diagonal are not zero, which the exchange of rows makes four to the right of it.
void solve(xr_vector<double>& a, xr_vector<V3>& b, u32 n)
{
    for (u32 i = 0; i < n; ++i)
    {
        const u32 below = std::min(i + 3, n), right = std::min(i + 5, n);
        u32 piv = i;
        for (u32 j = i + 1; j < below; ++j)
            if (std::abs(a[j * n + i]) > std::abs(a[piv * n + i]))
                piv = j;
        if (piv != i)
        {
            for (u32 k = i; k < right; ++k)
                std::swap(a[i * n + k], a[piv * n + k]);
            std::swap(b[i], b[piv]);
        }
        const double d = a[i * n + i];
        if (std::abs(d) < 1e-30)
            continue;
        for (u32 j = i + 1; j < below; ++j)
        {
            const double f = a[j * n + i] / d;
            if (f == 0.0)
                continue;
            for (u32 k = i; k < right; ++k)
                a[j * n + k] -= f * a[i * n + k];
            for (u32 c = 0; c < 3; ++c)
                b[j][c] -= f * b[i][c];
        }
    }
    for (u32 i = n; i--;)
    {
        const double d = a[i * n + i];
        V3 v = b[i];
        for (u32 k = i + 1; k < std::min(i + 5, n); ++k)
            for (u32 c = 0; c < 3; ++c)
                v[c] -= a[i * n + k] * b[k][c];
        for (u32 c = 0; c < 3; ++c)
            b[i][c] = std::abs(d) < 1e-30 ? 0.0 : v[c] / d;
    }
}

// The window's frames pulled toward a second-difference-smooth curve; two frames on each side
// beyond the window stay fixed, so position and speed come in from the original unchanged.
Series smooth_window(const Series& z, u32 W, double lambda)
{
    const u32 P = u32(z.size());
    const u32 n = 2 * W + 4, nf = 2 * W;
    const auto place = [&](u32 i) { return u32((int(P) + int(i) - int(W) - 2) % int(P)); };
    // D2 rows over the sequence; free columns 2..n-3
    xr_vector<double> m(nf * nf);
    xr_vector<V3> rhs(nf);
    for (u32 i = 0; i < nf; ++i)
    {
        m[i * nf + i] = 1.0;
        rhs[i] = z[place(i + 2)];
    }
    for (u32 r = 0; r + 2 < n; ++r)
    {
        // row r covers sequence entries r, r+1, r+2 with weights 1, -2, 1
        const double w[3] = {1.0, -2.0, 1.0};
        V3 fixed{};
        int fi[3];
        for (int k = 0; k < 3; ++k)
        {
            const u32 s = r + u32(k);
            fi[k] = (s >= 2 && s < n - 2) ? int(s - 2) : -1;
            if (fi[k] < 0)
                for (u32 c = 0; c < 3; ++c)
                    fixed[c] += w[k] * z[place(s)][c];
        }
        for (int a = 0; a < 3; ++a)
        {
            if (fi[a] < 0)
                continue;
            for (int b = 0; b < 3; ++b)
                if (fi[b] >= 0)
                    m[fi[a] * nf + fi[b]] += lambda * w[a] * w[b];
            for (u32 c = 0; c < 3; ++c)
                rhs[fi[a]][c] -= lambda * w[a] * fixed[c];
        }
    }
    solve(m, rhs, nf);
    Series out(z);
    for (u32 i = 0; i < nf; ++i)
        out[place(i + 2)] = rhs[i];
    return out;
}

// The window's worst curvature; with `inner`, away from the two seam frames.
double window_peak(const Series& y, u32 W, bool inner = false)
{
    const u32 P = u32(y.size());
    double peak = 0.0;
    for (int s = -int(W) - 1; s <= int(W); ++s)
        if (!inner || (s != -1 && s != 0))
            peak = std::max(peak, norm(second_diff(y, u32((int(P) + s) % int(P)))));
    return peak;
}

// Frames rebuilt on either side of the seam.
u32 window_of(u32 period)
{
    return u32(clampr(iFloor(float(period) * g_seam->window_share + 0.5f), g_seam->window_least, g_seam->window_most));
}

// The seam of one channel rebuilt; returns false when the result is no better than the original.
bool rebuild(Series& y, double floor, Kink& before, Kink& after)
{
    const SeamRules& rules = *g_seam;
    const u32 P = u32(y.size());
    const u32 W = window_of(P);
    if (2 * W + 4 > P)
        return false;
    xr_vector<double> chan(P), fwd(W), bwd(W);
    Series f(W), b(W);
    for (u32 c = 0; c < 3; ++c)
    {
        for (u32 i = 0; i < P; ++i)
            chan[i] = y[i][c];
        continuations(chan, W, fwd.data(), bwd.data());
        for (u32 k = 0; k < W; ++k)
            f[k][c] = fwd[k], b[k][c] = bwd[k];
    }
    Series z(y);
    for (int s = -int(W); s < int(W); ++s)
    {
        const double w = smootherstep((double(s) + double(W) + 0.5) / (2.0 * double(W)));
        for (u32 c = 0; c < 3; ++c)
        {
            if (s < 0)
                z[P + s][c] = (1.0 - w) * y[P + s][c] + w * b[W + s][c];
            else
                z[s][c] = (1.0 - w) * f[s][c] + w * y[s][c];
        }
    }
    Series best = z;
    for (const double lambda : rules.smoothings)
    {
        if (window_peak(best, W) <= rules.curve_most * before.own)
            break;
        best = smooth_window(z, W, lambda);
    }
    // Better at the seam, and no new hump inside the window: its worst curvature no more than the
    // clip's own allowance, what the window already had away from the seam, or a share of the seam kink.
    after = kink(best, floor);
    const double allowed = std::max({rules.curve_most * before.own, window_peak(y, W, true), rules.curve_of_seam * before.seam});
    if (after.seam >= before.seam || window_peak(best, W) > allowed)
        return false;
    y.swap(best);
    return true;
}

Fmatrix local_key(const RawTrack& t, const BuiltTrack* built, u32 frame)
{
    const CKeyQR& r = built && built->rot ? built->r[frame] : t.r[t.flags & flRKeyAbsent ? 0 : frame];
    Fquaternion q;
    q.set(r.w * KEY_QuantI, r.x * KEY_QuantI, r.y * KEY_QuantI, r.z * KEY_QuantI);

    const auto at = [](const auto& k, const Fvector& size, const Fvector& init) {
        return Fvector{k.x1 * size.x + init.x, k.y1 * size.y + init.y, k.z1 * size.z + init.z};
    };
    Fvector p = t.init_t;
    if (built && built->pos)
        p = at(built->t[frame], built->size_t_, built->init_t);
    else if ((t.flags & flTKeyPresent) && (t.flags & flTKey16IsBit))
        p = at(static_cast<const CKeyQT16*>(t.t)[frame], t.size_t_, t.init_t);
    else if (t.flags & flTKeyPresent)
        p = at(static_cast<const CKeyQT8*>(t.t)[frame], t.size_t_, t.init_t);

    Fmatrix m;
    m.mk_xform(q, p);
    return m;
}

// Whether the rebuild parts bones the clip holds together. Every pair of bones of different chains is
// looked at over the rebuilt frames, each bone in the other's own space: a turn of either shows there
// as well as a shift.
bool parts_bones(const xr_vector<RawTrack>& tracks, const xr_vector<BuiltTrack>& built, const xr_vector<u16>& parents,
    u32 count)
{
    const u32 n = u32(tracks.size());
    xr_vector<u8> related(size_t(n) * n, 0); // [a * n + b]: b is a or one of its ancestors
    xr_vector<u32> depth(n, 0), order(n);
    for (u32 i = 0; i < n; ++i)
    {
        order[i] = i;
        related[size_t(i) * n + i] = 1;
        for (u16 p = parents[i]; p < n && depth[i] < n; p = parents[p], ++depth[i])
            related[size_t(i) * n + p] = 1;
    }
    std::sort(order.begin(), order.end(), [&](u32 a, u32 b) { return depth[a] < depth[b]; });

    const u32 period = count - 1, W = window_of(period);
    xr_vector<u32> frames;
    for (u32 f = period - W; f <= period; ++f)
        frames.push_back(f);
    for (u32 f = 0; f < W; ++f)
        frames.push_back(f);

    const auto pose = [&](bool rebuilt) {
        xr_vector<Fmatrix> world(frames.size() * n);
        for (size_t f = 0; f < frames.size(); ++f)
            for (const u32 i : order)
            {
                const Fmatrix local = local_key(tracks[i], rebuilt ? &built[i] : nullptr, frames[f]);
                Fmatrix& w = world[f * n + i];
                if (parents[i] < n)
                    w.mul_43(world[f * n + parents[i]], local);
                else
                    w = local;
            }
        return world;
    };
    const xr_vector<Fmatrix> raw = pose(false), now = pose(true);

    xr_vector<u8> moved_chain(n, 0); // the bone or one above it was rebuilt
    for (const u32 i : order)
        moved_chain[i] = built[i].rot || built[i].pos || (parents[i] < n && moved_chain[parents[i]]);

    // Four bones b against one bone a at a time: b's place in a's space (a key's rotation is orthonormal, so its transpose
    // is its inverse).
    struct Places
    {
        xr_vector<float> x, y, z; // by the frame and the bone
        Places(const xr_vector<Fmatrix>& world, size_t frames, u32 n, u32 row) : x(frames * row), y(frames * row), z(frames * row)
        {
            for (size_t f = 0; f < frames; ++f)
                for (u32 i = 0; i < n; ++i)
                {
                    const Fvector& c = world[f * n + i].c;
                    x[f * row + i] = c.x;
                    y[f * row + i] = c.y;
                    z[f * row + i] = c.z;
                }
        }
    };
    struct Seen
    {
        __m128 v[3];
    };
    const u32 row = (n + 3) & ~3u;
    const Places raw_places(raw, frames.size(), n, row), now_places(now, frames.size(), n, row);
    const auto seen_from = [row](const Fmatrix& a, const Places& places, size_t f, u32 b) {
        const size_t at = f * row + b;
        const __m128 x = _mm_sub_ps(_mm_loadu_ps(&places.x[at]), _mm_set1_ps(a.c.x));
        const __m128 y = _mm_sub_ps(_mm_loadu_ps(&places.y[at]), _mm_set1_ps(a.c.y));
        const __m128 z = _mm_sub_ps(_mm_loadu_ps(&places.z[at]), _mm_set1_ps(a.c.z));
        const auto along = [&](const Fvector& axis) {
            return _mm_add_ps(_mm_add_ps(_mm_mul_ps(x, _mm_set1_ps(axis.x)), _mm_mul_ps(y, _mm_set1_ps(axis.y))),
                _mm_mul_ps(z, _mm_set1_ps(axis.z)));
        };
        return Seen{{along(a.i), along(a.j), along(a.k)}};
    };
    const float parts_most = g_seam->parts_most;
    for (u32 a = 0; a < n; ++a)
        for (u32 four = 0; four < n; four += 4)
        {
            u32 looked_at = 0;
            for (u32 b = four; b < std::min(four + 4, n); ++b)
                if (!related[size_t(a) * n + b] && !related[size_t(b) * n + a] && (moved_chain[a] || moved_chain[b]))
                    looked_at |= 1u << (b - four);
            if (!looked_at)
                continue;
            Seen lo = seen_from(raw[a], raw_places, 0, four), hi = lo;
            __m128 moved = _mm_setzero_ps(); // squared
            for (size_t f = 0; f < frames.size(); ++f)
            {
                const Seen was = seen_from(raw[f * n + a], raw_places, f, four);
                const Seen is = seen_from(now[f * n + a], now_places, f, four);
                __m128 off[3];
                for (int axis = 0; axis < 3; ++axis)
                {
                    lo.v[axis] = _mm_min_ps(lo.v[axis], was.v[axis]);
                    hi.v[axis] = _mm_max_ps(hi.v[axis], was.v[axis]);
                    off[axis] = _mm_sub_ps(was.v[axis], is.v[axis]);
                    off[axis] = _mm_mul_ps(off[axis], off[axis]);
                }
                moved = _mm_max_ps(moved, _mm_add_ps(_mm_add_ps(off[0], off[1]), off[2]));
            }
            const __m128 swings = _mm_max_ps(_mm_max_ps(_mm_sub_ps(hi.v[0], lo.v[0]), _mm_sub_ps(hi.v[1], lo.v[1])),
                _mm_sub_ps(hi.v[2], lo.v[2]));
            const __m128 parted = _mm_cmpgt_ps(_mm_sqrt_ps(moved), _mm_add_ps(swings, _mm_set1_ps(parts_most)));
            if (u32(_mm_movemask_ps(parted)) & looked_at)
                return true;
        }
    return false;
}
} // namespace

bool Enabled()
{
    static const bool on = !strstr(Core.Params, "-anim_raw_loops");
    return on;
}

Result Close(const xr_vector<RawTrack>& tracks, const xr_vector<u16>& parents, u32 count, u16 def_flags,
    xr_vector<BuiltTrack>& built)
{
    Result res;
    built.assign(tracks.size(), {});
    // A root mover carries the body forward on purpose and comes back by moving the object: its
    // seam is the design, not a defect.
    if ((def_flags & (esmStopAtEnd | esmFX | esmRootMover)) || count < g_seam->least_frames + 1)
        return res;

    // Every key of the moving tracks, decoded: rotations as rotation vectors from the first key,
    // unwrapped along the clip, so a bone turning past half a turn stays one continuous curve.
    struct Chan
    {
        Series rot, pos;
        Q4 ref{};
    };
    xr_vector<Chan> chans(tracks.size());
    bool moving = false;
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const RawTrack& t = tracks[i];
        Chan& c = chans[i];
        if (!(t.flags & flRKeyAbsent))
        {
            moving = true;
            c.ref = to_q4(t.r[0]);
            const Q4 inv = qconj(c.ref);
            c.rot.resize(count);
            for (u32 k = 0; k < count; ++k)
            {
                V3 r = qlog(qmul(inv, to_q4(t.r[k])));
                const double a = norm(r);
                if (k && a > 1e-9)
                {
                    // the same rotation is every angle a + 2 pi m about the axis: the one nearest
                    // the previous key
                    const V3& prev = c.rot[k - 1];
                    V3 best = r;
                    double best_d = DBL_MAX;
                    for (int m = -3; m <= 3; ++m)
                    {
                        const double s = (a + double(PI_MUL_2) * m) / a;
                        const V3 v{r[0] * s, r[1] * s, r[2] * s};
                        const double d = norm({v[0] - prev[0], v[1] - prev[1], v[2] - prev[2]});
                        if (d < best_d)
                            best_d = d, best = v;
                    }
                    r = best;
                }
                c.rot[k] = r;
            }
        }
        if (t.flags & flTKeyPresent)
        {
            moving = true;
            c.pos.resize(count);
            for (u32 k = 0; k < count; ++k)
            {
                Fvector v;
                if (t.flags & flTKey16IsBit)
                {
                    const CKeyQT16& q = static_cast<const CKeyQT16*>(t.t)[k];
                    v.set(q.x1 * t.size_t_.x + t.init_t.x, q.y1 * t.size_t_.y + t.init_t.y, q.z1 * t.size_t_.z + t.init_t.z);
                }
                else
                {
                    const CKeyQT8& q = static_cast<const CKeyQT8*>(t.t)[k];
                    v.set(q.x1 * t.size_t_.x + t.init_t.x, q.y1 * t.size_t_.y + t.init_t.y, q.z1 * t.size_t_.z + t.init_t.z);
                }
                c.pos[k] = {v.x, v.y, v.z};
            }
        }
    }
    if (!moving)
        return res;

    // A loop comes back near where it began at all - a one-shot marked as a cycle does not, and
    // is left alone.
    const SeamRules& rules = *g_seam;
    const auto floor_of = [&](const Chan& c, const Series* s) { return s == &c.rot ? rules.floor_turn : rules.floor_place; };
    const auto closes = [&](const Series& y) { return gap(y) <= rules.gap_most * swing(y); };
    u32 swinging = 0, open = 0;
    for (const Chan& c : chans)
        for (const Series* s : {&c.rot, &c.pos})
        {
            if (s->empty() || swing(*s) < floor_of(c, s))
                continue;
            ++swinging;
            open += closes(*s) ? 0 : 1;
        }
    if (!swinging || double(open) > rules.open_most * double(swinging))
        return res;

    // The engine's cycle runs over count-1 frames and shows the last key at the instant time
    // turns back to the first, so the seam runs from key count-2 to key 0, and the last key of a
    // rebuilt channel is its first one. A clip that ends a step or more short of its start gets
    // there in a jump, a kink like any other.
    const u32 period = count - 1;
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        Chan& c = chans[i];
        const RawTrack& t = tracks[i];
        BuiltTrack& out = built[i];
        const auto seam = [&](const Series& full, Series& y, double floor) {
            if (swing(y) < floor || !closes(full))
                return false;
            Kink before = kink(y, floor), after;
            if (before.ratio() <= rules.least_kink)
                return false;
            if (rests_on_one_side(y, floor))
            {
                ++res.resting;
                return false;
            }
            if (!rebuild(y, floor, before, after))
                return false;
            ++res.rebuilt;
            res.worst_before = std::max(res.worst_before, float(before.ratio()));
            res.worst_after = std::max(res.worst_after, float(after.ratio()));
            return true;
        };

        if (!c.rot.empty())
        {
            Series y(c.rot.begin(), c.rot.begin() + period);
            const Series original = y;
            if (seam(c.rot, y, rules.floor_turn))
            {
                // the frames the window left alone keep their keys bit for bit
                out.rot = true;
                out.r.resize(count);
                for (u32 k = 0; k < period; ++k)
                    out.r[k] = y[k] == original[k] ? t.r[k] : to_key(qnorm(qmul(c.ref, qexp(y[k]))));
                out.r[period] = out.r[0];
            }
        }

        if (!c.pos.empty())
        {
            Series y(c.pos.begin(), c.pos.begin() + period);
            if (seam(c.pos, y, rules.floor_place))
            {
                out.pos = true;
                y.push_back(y[0]);
                Fvector lo{float(y[0][0]), float(y[0][1]), float(y[0][2])}, hi = lo;
                for (const V3& v : y)
                {
                    const Fvector f{float(v[0]), float(v[1]), float(v[2])};
                    lo.min(f);
                    hi.max(f);
                }
                out.init_t.add(lo, hi).mul(0.5f);
                out.size_t_.sub(hi, lo).mul(0.5f / 32767.f);
                for (u32 a = 0; a < 3; ++a)
                    if (out.size_t_[a] < 1e-9f)
                        out.size_t_[a] = 1e-9f;
                out.t.resize(count);
                for (u32 k = 0; k < count; ++k)
                {
                    const auto q = [&](u32 a) {
                        return s16(clampr(iFloor(float((y[k][a] - out.init_t[a]) / out.size_t_[a]) + 0.5f), -32767, 32767));
                    };
                    out.t[k] = {q(0), q(1), q(2)};
                }
            }
        }
    }
    if (res.rebuilt && parts_bones(tracks, built, parents, count))
    {
        built.assign(tracks.size(), {});
        res.rebuilt = 0;
        res.parted = true;
    }
    return res;
}
} // namespace anim_loop
