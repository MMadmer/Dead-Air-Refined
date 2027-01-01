#include "stdafx.h"
#include "Light_Render_Direct.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
struct LampShadowSize
{
    float distance_root, brightness_root, facing_root, facing, range_root, range, cone_root, cone, step, margin;

    void Read(const Tuning::Section& in)
    {
        in(distance_root, "distance_root", 0.01f);
        in(brightness_root, "brightness_root", 0.01f);
        in(facing_root, "facing_root", 0.01f);
        in(facing, "facing", 0.f, 1.f);
        in(range_root, "range_root", 0.01f);
        in(range, "range", 0.01f);
        in(cone_root, "cone_root", 0.01f);
        in(cone, "cone", 0.1f);
        in(step, "step", 0.f);
        in(margin, "margin", 0.f);
    }
};
static const Tuning::Table<LampShadowSize> g_lamp_shadow_size{"engine_lamps_shadow_size"};

void CLight_Compute_XFORM_and_VIS::compute_xf_spot(light* L)
{
    // Build EYE-space xform
    Fvector L_dir, L_up, L_right, L_pos;
    L_dir.set(L->direction);
    L_dir.normalize();

    if (L->right.square_magnitude() > EPS)
    {
        // use specified 'up' and 'right', just enshure ortho-normalization
        L_right.set(L->right);
        L_right.normalize();
        L_up.crossproduct(L_dir, L_right);
        L_up.normalize();
        L_right.crossproduct(L_up, L_dir);
        L_right.normalize();
    }
    else
    {
        // auto find 'up' and 'right' vectors
        L_up.set(0, 1, 0);
        if (_abs(L_up.dotproduct(L_dir)) > .99f)
            L_up.set(0, 0, 1);
        L_right.crossproduct(L_up, L_dir);
        L_right.normalize();
        L_up.crossproduct(L_dir, L_right);
        L_up.normalize();
    }
    L_pos.set(L->position);

    //
    int _cached_size = L->X.S.size;
    L->X.S.posX = L->X.S.posY = 0;
    L->X.S.size = g_lamp_shadow_map->most;
    L->X.S.transluent = FALSE;

    // Compute approximate screen area (treating it as an point light) - R*R/dist_sq
    // Note: we clamp screen space area to ONE, although it is not correct at all
    float dist = Device.vCameraPosition.distance_to(L->spatial.sphere.P) - L->spatial.sphere.R;
    if (dist < 0)
        dist = 0;
    float ssa = clampr(L->range * L->range / (1.f + dist * dist), 0.f, 1.f);

    // compute intensity
    float intensity0 = (L->color.r + L->color.g + L->color.b) / 3.f;
    float intensity1 = (L->color.r * 0.2125f + L->color.g * 0.7154f + L->color.b * 0.0721f);
    float intensity = (intensity0 + intensity1) / 2.f; // intensity1 tends to underestimate...

    const LampShadowSize& tuned = *g_lamp_shadow_size;
    // compute how much duelling frusta occurs	[-1..1]-> 1 + [-facing .. +facing]
    float duel_dot = 1.f - tuned.facing * Device.vCameraDirection.dotproduct(L_dir);

    // compute how large the light is - give more texels to larger lights
    float sizefactor = L->range / tuned.range;

    // compute how wide the light frustum is
    float widefactor = L->cone / deg2rad(tuned.cone);

    // factors
    float factor0 = powf(ssa, 1.f / tuned.distance_root); // ssa is quadratic
    float factor1 = powf(intensity, 1.f / tuned.brightness_root); // less perceptually important?
    float factor2 = powf(duel_dot, 1.f / tuned.facing_root); // difficult to fast-change this -> visible
    float factor3 = powf(sizefactor, 1.f / tuned.range_root); // this shouldn't make much difference
    float factor4 = powf(widefactor, 1.f / tuned.cone_root); // make it linear ???
    float factor = ps_r2_ls_squality * factor0 * factor1 * factor2 * factor3 * factor4;

    // final size calc
    u32 _size = iFloor(factor * float(g_lamp_shadow_map->usual));
    if (_size < g_lamp_shadow_map->least)
        _size = g_lamp_shadow_map->least;
    if (_size > g_lamp_shadow_map->most)
        _size = g_lamp_shadow_map->most;
    int _epsilon = iCeil(float(_size) * tuned.step);
    int _diff = _abs(int(_size) - int(_cached_size));
    L->X.S.size = (_diff >= _epsilon) ? _size : _cached_size;

    // make N pixel border
    L->X.S.view.build_camera_dir(L_pos, L_dir, L_up);

    // _min(L->cone + margin, PI*0.98f) - Here, it is needed to enlarge the shadow map frustum to include also
    // displaced pixels and the pixels neighbor to the examining one.
    // Near plane: the reference builds every local shadow projection from the fixed
    // near plane of the table. Feeding the per-lamp virtual_size here (the reference cannot -
    // set_virtual_size is an empty stub there, so the spawn value never reaches the
    // renderer) silently rescales the depth bias per lamp: ps_r2_ls_depth_bias is an
    // offset in post-projective depth, so its worth in world units goes as 1/near. A lamp
    // authored with virtual_size 0.5 ends up with ~5x less effective bias than the
    // reference gives it - which is why shadow acne showed up on some walls and not
    // others, from the same cvar that is itself at parity.
    L->X.S.project.build_projection(
        _min(L->cone + deg2rad(tuned.margin), PI * 0.98f), 1.f, g_lamp_shadow_map->near_plane, L->range + EPS_S);
    L->X.S.combine.mul(L->X.S.project, L->X.S.view);
}
} // namespace xray::render
