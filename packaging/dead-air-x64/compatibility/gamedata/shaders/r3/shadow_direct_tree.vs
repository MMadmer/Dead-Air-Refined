#pragma hlsl 2021
#include "common.h"
#include "tree_instance.h"
#include "da_wind_field.h"
#include "da_tree_bend.h"
#ifdef DA_TREE_GD
#include "da_gd_tree.h"
#endif

// The tree's shadow caster. The SAME deformation as deffer_tree_flat.vs, in every shadow pass
// (the sun cascades and the local lights): the shadow is the crown's shadow and not a stiff
// copy standing beside it.
uniform float3x4 m_xform;
uniform float3x4 m_xform_v;
uniform float4 consts;
uniform float4 c_scale, c_bias, wind, wave;
uniform float4 c_sun;
uniform float4 c_tree;
uniform float4 da_rest_pose;	// x 1 = the rain's occlusion map: the crown at rest

#ifdef USE_AREF
v2p_shadow_direct_aref main(v_shadow_direct_aref I, uint instance_id : SV_InstanceID
#ifdef DA_TREE_GD
    , uint gd_ref : GDREF
#endif
)
#else
v2p_shadow_direct main(v_shadow_direct I, uint instance_id : SV_InstanceID
#ifdef DA_TREE_GD
    , uint gd_ref : GDREF
#endif
)
#endif
{
#ifdef USE_AREF
    v2p_shadow_direct_aref O;
#else
    v2p_shadow_direct O;
#endif

    float3x4 local_xform = m_xform;
    float4 local_c_sun = c_sun;
    float4 local_c_tree = c_tree;
#ifdef DA_TREE_GD
    {
        // GPU-driven trees: the instance's rows from the registry (da_gd_tree.h).
        const da_gd_rows gd = da_gd_tree_rows(gd_ref);
        local_xform = gd.xform;
        local_c_sun = gd.c_sun;
        local_c_tree = gd.c_tree;
    }
#else
    if (tree_instance_control.x > 0.5f)
    {
        local_xform = tree_instance_xform(instance_id);
        local_c_sun = tree_instance_sun(instance_id);
        local_c_tree = tree_instance_tree(instance_id);
    }
#endif

    float3 pos = mul(local_xform, I.P);
    float base = local_xform._24;
    // Height above the root, never below it. Root and butt geometry sits under the pivot on
    // many models (spruces above all); a negative height would turn the length-keeping drop
    // below into a lift of twice the depth and float the tree on its mirrored roots.
    float H = max(pos.y - base, 0.0f);
#ifdef USE_AREF
    float frac = I.tc.z * consts.x;
#else
    // Opaque caster geometry carries no flexibility channel: the trunk, which the trunk
    // profile in da_tree_bend moves; only the branch extras stay off it.
    float frac = 0.0f;
#endif

    const float3 root3 = float3(local_xform._14, local_xform._24, local_xform._34);
    // The bend itself lives in da_tree_bend.h - one deformation for the crown, the trunk and
    // the shadow. c_sun.z is the crown's CPU-integrated oscillator state, c_sun.w its
    // natural-frequency factor from the model's real height; the hash is the fallback for a
    // tree that carries neither.
    da_tree_bend_in bi;
    bi.pos = pos;
    bi.root = root3;
    bi.H = H;
    bi.tree_h = local_c_tree.x;
    bi.frac = frac;
    bi.q_state = local_c_sun.z;
    bi.freq_k = local_c_sun.w > 0.01f ? local_c_sun.w : (0.82f + 0.42f * da_wf_hash(root3.xz * 0.37f));
    bi.flex_gate = da_tree_row_gate(local_c_tree.w);
    float2 result = da_tree_bend(bi, wave, wind, float3(local_c_tree.yz, da_tree_row_valid(local_c_tree.w)));
    // The rain's occlusion map takes the crown at rest (da_rest_pose).
    result *= 1.0f - da_rest_pose.x;
    const float drop = H - sqrt(max(H * H - dot(result, result), 0.0f));

    float4 f_pos = float4(pos.x + result.x, pos.y - drop, pos.z + result.y, 1);
    O.hpos = mul(m_VP, f_pos);
#ifdef USE_AREF
    O.tc0 = (I.tc * consts).xy;
#endif
#ifndef USE_HWSMAP
    O.depth = O.hpos.z;
#endif
    return O;
}
FXVS;
