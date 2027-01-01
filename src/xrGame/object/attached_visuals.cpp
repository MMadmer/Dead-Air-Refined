// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "object/attached_visuals.h"

#include "base/bind_pose.h"
#include "object/GameObject.h"
#include "xrEngine/IRenderable.h"
#include "xrEngine/Render.h"
#include "xrEngine/device.h"

namespace
{
u32 s_last_hung = 0; // one count for all objects: an id of an object that has gone comes back with another
} // namespace

AttachedVisuals::~AttachedVisuals()
{
    for (Hung& one : m_hung)
        GEnv.Render->model_Delete(one.visual);
    for (Gone& one : m_gone)
        GEnv.Render->model_Delete(one.visual);
}

u32 AttachedVisuals::Hang(const shared_str& owner, const Look& look)
{
    DeleteGone();
    const size_t most = g_hung_models->most;
    if (m_hung.size() >= most || m_hung.size() + m_gone.size() >= 2 * most)
        return 0;
    IRenderVisual* const visual = GEnv.Render->model_Create(look.visual.c_str());
    if (!visual)
        return 0;
    if (IKinematics* const bones = visual->dcast_PKinematics())
    {
        if (visual->dcast_PKinematicsAnimated())
            HoldBindPose(*bones);
        bones->CalculateBones(TRUE);
    }
    m_hung.push_back({++s_last_hung, owner, look.bone, look.offset, visual, look.shadow});
    return s_last_hung;
}

bool AttachedVisuals::Remove(const u32 id)
{
    const auto found = std::find_if(m_hung.begin(), m_hung.end(), [&](const Hung& one) { return one.id == id; });
    if (found == m_hung.end())
        return false;
    Drop(*found);
    m_hung.erase(found);
    return true;
}

void AttachedVisuals::RemoveOf(const shared_str& owner)
{
    std::erase_if(m_hung, [&](const Hung& one) {
        if (!(one.owner == owner))
            return false;
        Drop(one);
        return true;
    });
}

void AttachedVisuals::Drop(const Hung& one) { m_gone.push_back({one.visual, Device.dwFrame}); }

void AttachedVisuals::DeleteGone()
{
    // (The shadow of the first person is told again as the actor's frame passes, which it does not in a pause.)
    if (Device.Paused())
        return;
    for (Gone& one : m_gone)
        if (one.frame != Device.dwFrame)
            GEnv.Render->model_Delete(one.visual);
    std::erase_if(m_gone, [](const Gone& one) { return !one.visual; });
}

void AttachedVisuals::Show(CGameObject& object, SceneParts& parts, const u32 flags, const bool casters_alone) const
{
    if (m_hung.empty())
        return;
    IRenderVisual* const body = object.Visual();
    IKinematics* const bones = body ? body->dcast_PKinematics() : nullptr;
    if (bones)
        bones->CalculateBones();
    for (const Hung& one : m_hung)
    {
        if (casters_alone && !one.shadow)
            continue;
        Fmatrix place = object.XFORM();
        if (one.bone.size())
        {
            const u16 bone = bones ? bones->LL_BoneID(one.bone) : BI_NONE;
            if (bone == BI_NONE || !bones->LL_GetBoneVisible(bone))
                continue;
            place.mulB_43(bones->LL_GetTransform(bone));
        }
        place.mulB_43(one.offset);
        parts.add(object, one.visual, place, flags | (one.shadow ? 0 : ScenePart::Unshadowed));
    }
}
