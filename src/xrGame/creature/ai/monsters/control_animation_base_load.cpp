#include "StdAfx.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/motion_set.h"
#include "object/GameObject.h"

bool CControlAnimationBase::AddAnim(EMotionAnim ma, pcstr tn, int s_id, SVelocityParam* vel, EPState p_s,
    const SAnimItem::Effects& fxs, bool required /*= true*/)
{
    const auto visual = smart_cast<IKinematicsAnimated*>(m_object->Visual());
    VERIFY(visual);

    if (!required)
    {
        string128 buf;
        strconcat(buf, tn, "0");
        if (!visual->ID_Cycle_Safe(buf).valid() &&
            !visual->ID_Cycle_Safe(tn).valid())
        {
            return false;
        }
    }

    SAnimItem* new_item = xr_new<SAnimItem>();

    new_item->target_name = tn;
    new_item->spec_id = s8(s_id);
    new_item->velocity = *vel;
    new_item->pos_state = p_s;
    new_item->count = 0;

    const auto fx_exist = [&visual](const anim_string& anim_fx)
    {
        if (anim_fx.empty())
            return false;
        return visual->ID_FX_Safe(anim_fx.c_str()).valid();
    };

    if (fx_exist(fxs.front))
        new_item->fxs.front = fxs.front;

    if (fx_exist(fxs.back))
        new_item->fxs.back = fxs.back;

    if (fx_exist(fxs.left))
        new_item->fxs.left = fxs.left;

    if (fx_exist(fxs.right))
        new_item->fxs.right = fxs.right;

    xr_delete(m_anim_storage[ma]);
    m_anim_storage[ma] = new_item;
    return true;
}

void CControlAnimationBase::take(const MotionSet& set, pcstr section, bool effects)
{
    m_set = &set;
    accel_load(section);

    for (u32 place = 0; place < eAnimCount; ++place)
    {
        for (const MotionSet::Motion& motion : set.motions(EMotionAnim(place)))
        {
            SVelocityParam own;
            if (!motion.own_gait.empty())
                own.Load(section, motion.own_gait.c_str());
            SVelocityParam& gait = motion.own_gait.empty() ? m_object->move().get_velocity(motion.gait) : own;

            if (AddAnim(EMotionAnim(place), motion.prefix.c_str(), motion.number, &gait, motion.pose,
                    effects && motion.effects ? set.effects() : SAnimItem::Effects{}, !motion.optional))
                break;
        }
    }

#ifdef DEBUG
    accel_chain_test();
#endif
}

pcstr CControlAnimationBase::prefix(EMotionAnim motion) const
{
    return has(motion) ? m_anim_storage[motion]->target_name.c_str() : "";
}
