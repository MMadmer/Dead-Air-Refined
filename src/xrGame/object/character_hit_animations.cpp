#include "StdAfx.h"

#include "object/character_hit_animations.h"

#include "object/entity_alive.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Tuning.h"
#include "object/animation_utils.h"
#include "object/GameObject.h"

namespace
{
// configs\engine\blow_motions.ltx
struct BlowMotions
{
    shared_str from_behind, from_front, to_right, to_left, turn_right, turn_left, legs_right, legs_left;
    shared_str base_bone;
    float power, turn_power, aside_from, channel_factor;
    float blocks_for, weaker_for, weaker;

    void Read(const Tuning::Section& in)
    {
        in(from_behind, "from_behind");
        in(from_front, "from_front");
        in(to_right, "to_right");
        in(to_left, "to_left");
        in(turn_right, "turn_right");
        in(turn_left, "turn_left");
        in(legs_right, "legs_right");
        in(legs_left, "legs_left");
        in(base_bone, "base_bone");
        in(power, "power");
        in(turn_power, "turn_power");
        in(aside_from, "aside_from");
        in(channel_factor, "channel_factor");
        in(blocks_for, "blocks_for");
        in(weaker_for, "weaker_for");
        in(weaker, "weaker");
    }
};
const Tuning::Table<BlowMotions> g_blow_motions{"engine_blow_motions"};
} // namespace

void character_hit_animation_controller::SetupHitMotions(IKinematicsAnimated& ca)
{
    const BlowMotions& named = *g_blow_motions;
    bkhit_motion = ca.LL_MotionID(named.from_behind.c_str());
    fvhit_motion = ca.LL_MotionID(named.from_front.c_str());
    rthit_motion = ca.LL_MotionID(named.to_right.c_str());
    lthit_motion = ca.LL_MotionID(named.to_left.c_str());

    turn_right = ca.LL_MotionID(named.turn_right.c_str());
    turn_left = ca.LL_MotionID(named.turn_left.c_str());

    hit_downl = ca.LL_MotionID(named.legs_left.c_str());
    hit_downr = ca.LL_MotionID(named.legs_right.c_str());

    base_bone = smart_cast<IKinematics*>(&ca)->LL_BoneID(named.base_bone);
    for (u16 i = 0; num_anims > i; ++i)
        block_blends[i] = {};
}

IC void play_cycle(IKinematicsAnimated* CA, const MotionID& m, u8 channel, BlendRef& blend_block, float base_power)
{
    if (!m.valid())
        return;

    const BOOL mixin = TRUE;
    float power = base_power;
    if (blend_block)
    {
        float blend_pecent = blend_block->timeCurrent / blend_block->timeTotal;
        if (blend_pecent < g_blow_motions->blocks_for)
            return;
        if (blend_pecent < g_blow_motions->weaker_for)
            power *= g_blow_motions->weaker;
    }
    blend_block = CA->PlayCycle(m, mixin, nullptr, nullptr, channel);
    if (blend_block)
    {
        // Hit channels own their power and falloff independently from normal cycles.
        blend_block->blendAmount = power;
        blend_block->blendPower = power;
    }
}

void character_hit_animation_controller::PlayHitMotion(
    const Fvector& dir, const Fvector& bone_pos, u16 bi, CEntityAlive& ea, const float share) const
{
    IRenderVisual* pV = ea.Visual();
    IKinematicsAnimated* CA = smart_cast<IKinematicsAnimated*>(pV);
    IKinematics* K = smart_cast<IKinematics*>(pV);

    if (!(K->LL_BoneCount() > bi))
        return;

    Fvector dr = dir;
    Fmatrix m;
    GetBaseMatrix(m, ea);

    m.invert();
    m.transform_dir(dr);
    //
    Fvector hit_point;
    K->LL_GetTransform(bi).transform_tiny(hit_point, bone_pos);
    ea.XFORM().transform_tiny(hit_point);
    m.transform_tiny(hit_point);
    Fvector torqu;
    torqu.crossproduct(dr, hit_point);
    hit_point.x = 0;

    float rotational_ammount =
        share * hit_point.magnitude() * g_blow_motions->power * g_blow_motions->turn_power; //_abs(torqu.x)

    if (torqu.x < 0)
        play_cycle(CA, hit_downr, 3, block_blends[7], share);
    else
        play_cycle(CA, hit_downl, 3, block_blends[6], share);

    if (!IsEffected(bi, *K))
        return;
    if (torqu.x < 0)
        play_cycle(CA, turn_right, 2, block_blends[4], rotational_ammount);
    else
        play_cycle(CA, turn_left, 2, block_blends[5], rotational_ammount);

    dr.x = 0;
    dr.normalize_safe();

    dr.mul(g_blow_motions->power);
    if (dr.y > g_blow_motions->aside_from)
        play_cycle(CA, rthit_motion, 2, block_blends[0], share * _abs(dr.y));
    else if (dr.y < -g_blow_motions->aside_from)
        play_cycle(CA, lthit_motion, 2, block_blends[1], share * _abs(dr.y));

    if (dr.z < 0.f)
        play_cycle(CA, fvhit_motion, 2, block_blends[2], share * _abs(dr.z));
    else
        play_cycle(CA, bkhit_motion, 2, block_blends[3], share * _abs(dr.z));

    CA->LL_SetChannelFactor(2, g_blow_motions->channel_factor);
}

bool character_hit_animation_controller::IsEffected(u16 bi, IKinematics& ca) const
{
    return find_in_parents(base_bone, bi, ca);
}

void character_hit_animation_controller::GetBaseMatrix(Fmatrix& m, CEntityAlive& ea) const
{
    IKinematics* CA = smart_cast<IKinematics*>(ea.Visual());
    m.mul_43(ea.XFORM(), CA->LL_GetTransform(base_bone));
}
