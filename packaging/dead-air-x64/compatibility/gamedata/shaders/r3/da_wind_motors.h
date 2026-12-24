#pragma hlsl 2021
#ifndef DA_WIND_MOTORS_H
#define DA_WIND_MOTORS_H

#include "da_wind_local.h"
#include "shared\frame_constants.h"

// What bends the plants besides the wind of the weather, per instance root.
//  * The sources of a place - blasts, anomalies, rotors, fans -, any number of them, from the field round the camera
//    (da_wind_local.h): one lookup whatever their number.
//  * What touches a plant a hand's width wide, finer than the field's cells, in up to 8 rows (env::Wind): a body
//    standing in the grass presses it radially outward, and when it moves on the CPU drives a damped spring-back; a
//    shot leaves a narrow line gust along its trace, a brief shiver.
// Rows: pos = (world xyz, radius-or-length),
//       par = (signed amplitude, 0 | dir.x, width | dir.z, kind: 0 press / 1+slope line).
// da_wm_info.x = number of live rows: the loop costs nothing while nobody is near.
#define da_wm_pos0 da_frame.da_wm_pos0
#define da_wm_pos1 da_frame.da_wm_pos1
#define da_wm_par0 da_frame.da_wm_par0
#define da_wm_par1 da_frame.da_wm_par1
static const float4 da_wm_info = da_frame.da_wm_info;
// The same rows as the previous frame drew with them, for the motion vectors (the vegetation
// G-buffer shaders bend a second time with the previous wind). da_wm_info_prev: x = the
// previous frame's live motor count, y = 1 while motion vectors are rendered - the second
// evaluation is skipped otherwise.
#define da_wm_pos0_prev da_frame.da_wm_pos0_prev
#define da_wm_pos1_prev da_frame.da_wm_pos1_prev
#define da_wm_par0_prev da_frame.da_wm_par0_prev
#define da_wm_par1_prev da_frame.da_wm_par1_prev
static const float4 da_wm_info_prev = da_frame.da_wm_info_prev;

bool da_wind_prev_on() { return da_wm_info_prev.y > 0.5f; }

// Motor row i of this frame or of the previous one. prev is a literal at every call site, so
// the unused side folds away and the rows stay direct constant-buffer reads.
void da_wm_row(int i, bool prev, out float4 P, out float4 A)
{
    // Both ternary sides are evaluated in HLSL, so each index must stay in range on its own.
    const int lo = min(i, 3);
    const int hi = max(i - 4, 0);
    if (prev)
    {
        P = (i < 4) ? da_wm_pos0_prev[lo] : da_wm_pos1_prev[hi];
        A = (i < 4) ? da_wm_par0_prev[lo] : da_wm_par1_prev[hi];
    }
    else
    {
        P = (i < 4) ? da_wm_pos0[lo] : da_wm_pos1[hi];
        A = (i < 4) ? da_wm_par0[lo] : da_wm_par1[hi];
    }
}

int da_wm_count(bool prev) { return int(prev ? da_wm_info_prev.x : da_wm_info.x); }
bool da_wm_any(bool prev) { return da_wm_count(prev) > 0 || da_wind_local_on(prev); }

// Horizontal bend (world XZ) for a vegetation instance rooted at root_w (xyz - the Y matters
// for the shot-trace height gate), scaled by height so tips move and roots stay planted.
// Returns a displacement to ADD to the wind result. press_w rises to 1 inside a press motor's
// footprint: the caller suppresses the wind wave with it, because grass held down by a boot
// must not keep waving mid-air. prev: the previous frame's motors.
float2 da_wind_motors_bend_ex(float3 root_w, float H, bool prev, out float press_w)
{
    // The field's lean is a share of the height: the front of a blast bends a plant from its root, whatever its height.
    float2 bend = da_wind_local_lean(root_w, prev) * H;
    press_w = 0.0f;
    const int count = da_wm_count(prev);
    [loop]
    for (int i = 0; i < count; ++i)
    {
        float4 P, A;
        da_wm_row(i, prev, P, A);
        [branch]
        if (P.w <= 0.0f || abs(A.x) <= 0.001f)
            continue;
#ifdef DA_WM_BODY_PRESS
        // (The bodies push a bush's axes where they touch them: da_wind_motors_body_push.)
        [branch]
        if (A.w == 0.0f)
            continue;
#endif

        float2 d = root_w.xz - P.xz;

        [branch]
        if (A.w > 0.5f)
        {
            // Line motor: a SPHERE-TRACED turbulent tube around the 3D flight path. The
            // bullet's wake is measured to the VERTEX (root XZ for tuft coherence, vertex
            // height for the vertical) - so a burst over the grass stirs nothing, a shot
            // into a tall bush shakes the branches AT the path, and a downward shot wakes
            // the grass out where the trace actually drops into it. The push runs mostly
            // ALONG the shot (the wake drags air with the bullet) with a radial spread.
            const float2 ldir = float2(A.y, A.z);
            const float along = clamp(dot(d, ldir), 0.0f, P.w);
            d -= ldir * along;
            const float dist_xz = length(d);
            const float trace_y = P.y + (A.w - 1.0f) * along;
            const float dy = trace_y - (root_w.y + H);
            const float dist3 = sqrt(dist_xz * dist_xz + dy * dy);
            [branch]
            // A bullet's wake is a hand's width, not a metre: the tube stays tight (45 cm cut,
            // 16 cm sigma). Bushes react at the hit because the wake is measured to the
            // VERTEX now, not because the tube was widened - a wide tube stirred the grass
            // under shots that passed a metre above it.
            if (dist3 > 0.45f)
                continue;
            const float t = dist3 * (1.0f / 0.16f);
            const float2 radial = (dist_xz > 0.02f) ? (d / dist_xz) : float2(-ldir.y, ldir.x);
            const float2 push = normalize(ldir * 0.75f + radial * 0.50f);
            // The lever is the height up to three metres, as it always was for bushes and low
            // branches, and fades to nothing by six: the wake shakes what it passes within
            // reach, it does not swing a crown twelve metres up by twelve metres (the spike a
            // shot through a tree used to leave).
            bend += push * (exp(-t * t) * A.x * min(H, max(0.0f, 6.0f - H)));
            continue;
        }

        const float dist = length(d);
        [branch]
        if (dist > P.w + A.z * 2.0f || dist < 0.001f)
            continue;

        const float t = dist / A.z;
        const float w = exp(-t * t);
        // The height lever belongs to grass, bushes and the branches a body brushes, where the
        // plant bends from its root. The reach is measured from the PRESSER, not from the
        // plant's own root, which is the rule the tree path has always used (h_body below in
        // da_tree_motors_bend): a body presses what is at its own level, up to 3.2 m above it
        // and no more than a metre below. Against the root it was measured before, and then
        // standing on a crate flattened - and rustled - the grass a metre and a half
        // underneath.
        const float h_body = (root_w.y + H) - P.y;
        const float reach = saturate(3.2f - h_body) * saturate(h_body + 1.0f);
        bend += (d / dist) * (w * A.x * H * reach);
        // (Only while the body is there: the amplitude of the spring-back swings below nothing.)
        press_w = max(press_w, w * reach * saturate(A.x * 2.0f));
    }
    return bend;
}

float2 da_wind_motors_bend(float3 root_w, float H, out float press_w)
{
    return da_wind_motors_bend_ex(root_w, H, false, press_w);
}

// Motors on tree-shader geometry: crowns, trunks and the bushes (Dead Air's bushes are tree
// models under flora\leaf_wave). The grass rule above - strength times height, measured at
// the tuft root - does not carry over. A boot flattens a blade of grass, a shoulder does not
// fold a branch, and a crown card is metres wide where a tuft is a hand: a footprint narrower
// than the card tears it into spikes, and a lever of the crown's height throws it out by
// metres. Two regimes, blended on the model height (c_tree.x - the height of the tallest part
// sharing the root):
//  * BUSH (under ~3 m): one plant. A press is measured at the root with the canopy radius
//    taken off the distance, so a body inside the bush leans the whole bush away from itself
//    and every card moves together; a shot through the canopy at card height shivers the
//    whole bush, softly in the vertical, so a card a metre tall does not tear.
//  * TREE (over ~4.5 m): the trunk is stiff and a body reaches no higher than it stands. A
//    press moves only the flexible foliage (authored frac) within 2.2 m above the presser's
//    feet, fading out by 3.2 m, with a body-wide footprint and a bounded travel; a shot gives
//    the low foliage a gentle, wide shiver (nothing above six metres).
// The field bends both from the root through the authored flexibility, the way the wind does.
// prev: the previous frame's motors; mask: what may reach the plant, a bit a row and da_wm_field_bit for the field.
static const uint da_wm_field_bit = 0x100u;
static const uint da_wm_all_bits = 0x1FFu;
float2 da_tree_motors_bend_masked(float3 pos, float3 root, float H, float tree_h, float frac, bool prev, uint mask)
{
    float2 bend = float2(0.0f, 0.0f);
    const int count = da_wm_count(prev);
    uint rows = mask & ((1u << uint(clamp(count, 0, 8))) - 1u);
    const float bush_k = saturate((4.5f - tree_h) * (1.0f / 1.5f));
    const float canopy = 0.4f * min(tree_h, 4.5f);
    // Foliage keeps trunks and thick branches (frac under 0.3) out of a press or a wake;
    // flex is the plain authored flexibility, what the wind and a blast bend by.
    const float foliage = saturate((frac - 0.3f) * 2.5f);
    const float flex = saturate(frac * 2.0f);
    const float vy = root.y + H;
    // A reed patch or a hedge is one model around one root metres wide: a body or a shot there
    // must move the stalks it reaches, not only the ones by the root. Past the canopy a vertex
    // bends from its own spot on the ground, so each stalk leans as one plant of its own.
    const float spread = length(pos.xz - root.xz);
    const float2 root_xz = lerp(root.xz, pos.xz, bush_k * saturate((spread - canopy) / max(canopy, 0.3f)));
    [branch]
    if ((mask & da_wm_field_bit) != 0u)
        bend += da_wind_local_lean(float3(root_xz.x, root.y, root_xz.y), prev) * (H * 0.8f * flex);
    [loop]
    while (rows != 0u)
    {
        const int i = int(firstbitlow(rows));
        rows &= rows - 1u;
        float4 P, A;
        da_wm_row(i, prev, P, A);
        [branch]
        if (P.w <= 0.0f || abs(A.x) <= 0.001f)
            continue;

        const float2 d_root = root_xz - P.xz;
        const float2 d_vert = pos.xz - P.xz;

        [branch]
        if (A.w > 0.5f)
        {
            // Shot trace. Bush: the root against the trace, canopy taken off, the plant's own
            // height as the vertical width. Tree: the vertex against the trace, a wide soft
            // wake (a card's corners are a metre apart) on the low foliage only.
            const float2 ldir = float2(A.y, A.z);
            float2 dr = d_root;
            const float along_r = clamp(dot(dr, ldir), 0.0f, P.w);
            dr -= ldir * along_r;
            const float dist_r = max(length(dr) - canopy, 0.0f);
            float2 dvt = d_vert;
            const float along_v = clamp(dot(dvt, ldir), 0.0f, P.w);
            dvt -= ldir * along_v;
            const float dist_v = length(dvt);
            [branch]
            if (min(dist_r, dist_v) > 1.2f)
                continue;
            const float dy_r = P.y + (A.w - 1.0f) * along_r - vy;
            const float dy_v = P.y + (A.w - 1.0f) * along_v - vy;
            const float sig_yb = max(0.30f, 0.35f * tree_h);
            const float tr = dist_r * (1.0f / 0.16f);
            const float tyb = dy_r / sig_yb;
            const float w_bush = exp(-tr * tr - tyb * tyb) * (0.8f * min(H, 1.2f));
            const float tv = dist_v * (1.0f / 0.45f);
            const float tyv = dy_v * (1.0f / 0.6f);
            const float w_tree = exp(-tv * tv - tyv * tyv) * (0.25f * min(H, 2.2f)) * foliage * saturate((6.0f - H) * 0.5f);
            const float2 off = lerp(dvt, dr, bush_k);
            const float off_len = length(off);
            const float2 radial = (off_len > 0.02f) ? (off / off_len) : float2(-ldir.y, ldir.x);
            const float2 push = normalize(ldir * 0.75f + radial * 0.50f);
            bend += push * (A.x * lerp(w_tree, w_bush, bush_k));
            continue;
        }

        const float dist_r = length(d_root);
        // Press. Bush: the root against the body, canopy taken off - a body in the bush leans
        // the plant as one, the boot-sized footprint (A.z) only softens the edge. Tree: the
        // vertex against the body - a shoulder's reach rather than a boot's, no higher than
        // the body stands, foliage only, the travel bounded (0.22 x height up to 2.2 m).
        const float dist_rb = max(dist_r - canopy, 0.0f);
        const float dist_v = length(d_vert);
        [branch]
        if (dist_rb > P.w + A.z * 2.0f && dist_v > 1.6f)
            continue;
        const float tb = dist_rb / A.z;
        const float w_bush = exp(-tb * tb) * (0.7f * H) * flex;
        const float tv = max(dist_v - 0.35f, 0.0f) * (1.0f / 0.45f);
        const float h_body = vy - P.y;
        const float reach = saturate(3.2f - h_body) * saturate(h_body + 1.0f);
        const float w_tree = exp(-tv * tv) * (0.22f * min(H, 2.2f)) * reach * foliage;
        const float2 dir_b = (dist_r > 0.02f) ? (d_root / dist_r) : float2(1.0f, 0.0f);
        // A soft centre: a card that straddles the body is not torn in two directions.
        const float2 dir_v = d_vert / max(dist_v, 0.5f);
        bend += lerp(dir_v * w_tree, dir_b * w_bush, bush_k) * A.x;
    }
    return bend;
}

float2 da_tree_motors_bend_ex(float3 pos, float3 root, float H, float tree_h, float frac, bool prev)
{
    return da_tree_motors_bend_masked(pos, root, H, tree_h, frac, prev, da_wm_all_bits);
}

float2 da_tree_motors_bend(float3 pos, float3 root, float H, float tree_h, float frac)
{
    return da_tree_motors_bend_ex(pos, root, H, tree_h, frac, false);
}

#ifdef DA_WM_BODY_PRESS
// The push of the bodies on a limb `base` + `dir` u `len` (world), u in 0..1, as the turn of its tip about its base (rad,
// the way it goes): a body is an upright one of da_wm_body_r to da_wm_body_h over its feet, it touches the limb where that
// passes nearest to it, and moves that point out of itself. A grass tuft is pressed by its root alone; a bush's limbs
// lean over the one who walks in it from stems a metre away.
static const float da_wm_body_r = 0.5f, da_wm_body_h = 1.75f;
float2 da_wind_motors_body_push(float3 base, float3 dir, float len, bool prev)
{
    float2 push = float2(0.0f, 0.0f);
    const int count = da_wm_count(prev);
    const float2 along = dir.xz * len;
    const float flat2 = dot(along, along), keep = 0.02f * len * len;
    [loop]
    for (int i = 0; i < count; ++i)
    {
        float4 P, A;
        da_wm_row(i, prev, P, A);
        [branch]
        if (P.w <= 0.0f || A.w != 0.0f || abs(A.x) <= 0.001f)
            continue;
        // As far along the limb as the body's height reaches; an upright limb is met half way up.
        const float top = P.y + da_wm_body_h - base.y;
        const float reach = dir.y > 0.02f ? saturate(top / (dir.y * len)) : 1.0f;
        const float u = clamp((dot(P.xz - base.xz, along) + 0.5f * reach * keep) / (flat2 + keep), 0.0f, reach);
        const float3 at = base + dir * (u * len);
        const float2 d = at.xz - P.xz;
        const float dist = length(d);
        [branch]
        if (dist >= da_wm_body_r)
            continue;
        // It eases in from the feet up and for a limb that starts at the head's height, and is none through the body's
        // middle: there its way turns round, and a limb the walker goes through passes from side to side.
        const float ease = saturate(top * 5.0f) * saturate((at.y - P.y + 0.3f) * 5.0f) * smoothstep(0.0f, 0.2f, dist);
        push += d * (ease * A.x * (da_wm_body_r - dist) / (max(dist, 1e-3f) * max(u * len, 0.4f)));
    }
    return push;
}
#endif

#endif // DA_WIND_MOTORS_H
