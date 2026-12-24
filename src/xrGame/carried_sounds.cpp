// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "carried_sounds.h"

#include "Level.h"

#include "Include/xrRender/Kinematics.h"

namespace
{
struct CarriedSound
{
    ref_sound sound;
    u16 bearer, bone;
    Fvector offset;
};

Lock g_carried_lock; // creatures start sounds side by side
xr_vector<CarriedSound> g_carried;
} // namespace

void carry_sound(const ref_sound& sound, const IGameObject& bearer, const Fvector& offset, u16 bone)
{
    if (!sound._feedback())
        return;
    ScopeLock lock(&g_carried_lock);
    const auto known = std::ranges::find(g_carried, sound._get(), [](const CarriedSound& c) { return c.sound._get(); });
    CarriedSound& carried = known != g_carried.end() ? *known : g_carried.emplace_back();
    carried = { sound, bearer.ID(), bone, offset };
}

void carry_sound(const SoundEvent& event, const IGameObject& bearer, const Fvector& offset, u16 bone)
{
    event.each([&](const ref_sound& sound) { carry_sound(sound, bearer, offset, bone); });
}

Fvector carried_place(const IGameObject& bearer, const Fvector& offset, u16 bone)
{
    Fmatrix place = bearer.XFORM();
    if (IKinematics* model = bone == BI_NONE ? nullptr : smart_cast<IKinematics*>(bearer.Visual()))
        place.mulB_43(model->LL_GetTransform(bone));
    Fvector at;
    place.transform_tiny(at, offset);
    return at;
}

void carried_sounds::update()
{
    ScopeLock lock(&g_carried_lock);
    std::erase_if(g_carried, [](const CarriedSound& carried) {
        // One that nobody else holds ends here; one whose object is gone sounds on where that was.
        const bool held = carried.sound._feedback() && carried.sound._get()->ref_count > 1;
        IGameObject* bearer = held ? Level().Objects.net_Find(carried.bearer) : nullptr;
        if (!bearer)
            return true;
        carried.sound.set_position(carried_place(*bearer, carried.offset, carried.bone));
        return false;
    });
}

void carried_sounds::clear()
{
    ScopeLock lock(&g_carried_lock);
    g_carried.clear();
}
