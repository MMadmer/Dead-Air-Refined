// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/Actor.h"
#include "item/CustomOutfit.h"
#include "Include/xrRender/Kinematics.h"
#include "object/Level.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/attached_visuals.h"
#include "item/InventoryOwner.h"
#include "object/seats/SeatOccupant.h"
#include "xrEngine/IGame_Level.h"

// The left-handed hud's sign (xr_ioc_cmd.cpp).
extern float g_hud_mirror;

namespace
{
// With the left-handed hud he casts as a left-hander: a reflection through the plane of the body's right axis is a
// mirror of the body's own x, and the weapon and gear move to the other hand with it.
void mirror(Fmatrix& m, const Fmatrix& body)
{
    Fvector n = body.i;
    n.normalize_safe();
    const float plane = body.c.dotproduct(n);
    m.i.mad(n, -2.f * m.i.dotproduct(n));
    m.j.mad(n, -2.f * m.j.dotproduct(n));
    m.k.mad(n, -2.f * m.k.dotproduct(n));
    m.c.mad(n, -2.f * (m.c.dotproduct(n) - plane));
}

// Visual names reach the engine both with and without the extension, so comparing two of them
// needs one common form.
shared_str normalized_visual(const shared_str& name)
{
    if (!name.size())
        return name;

    string_path stripped;
    xr_strcpy(stripped, name.c_str());
    if (pstr extension = strext(stripped))
        *extension = 0;
    xr_strlwr(stripped);
    return stripped;
}
} // namespace

// The model that should be casting. What the player wears in first person is a legs-only mesh -
// with an outfit on it comes from the outfit, and with nothing on it is still the legs model the
// character description names - so the caster is the third-person model of the same look. The
// rule follows the one the corpse uses in CActor::Die: the outfit's own npc_visual, else the
// neutral stalker. A mod that needs something else points [actor] shadow_visual at its model.
shared_str CActor::shadow_caster_visual() const
{
    shared_str name;

    const CCustomOutfit* outfit = GetOutfit();
    if (outfit && pSettings->line_exist(outfit->cNameSect(), "npc_visual"))
        name = pSettings->r_string(outfit->cNameSect(), "npc_visual");
    else if (pSettings->line_exist(cNameSect(), "shadow_visual"))
        name = pSettings->r_string(cNameSect(), "shadow_visual");
    else
        name = "actors\\stalker_neutral\\stalker_neutral_1";

    // Nothing to duplicate when the visible model is the complete one already.
    if (!name.size() || normalized_visual(name) == normalized_visual(cNameVisual()))
        return nullptr;

    return name;
}

shared_str CActor::FigureVisual() const
{
    const shared_str name = shadow_caster_visual();
    return name.size() ? name : cNameVisual();
}

void CActor::SitFor(Sitter* sitter)
{
    m_sitter = sitter;
    drop_shadow_caster();
}

void CActor::bind_shadow_caster(IKinematics* body)
{
    IKinematics* caster = smart_cast<IKinematics*>(m_shadow_caster);
    if (!caster)
    {
        drop_shadow_caster();
        return;
    }

    // The caster is a different mesh on the same rig: its bones stand where the actor's of the same names do. A bone the
    // actor's rig does not have simply follows its parent.
    caster->FollowPose(body);
}

void CActor::update_shadow_caster(bool enabled)
{
    const bool needed =
        enabled && g_Alive() && !sitting() && Level().CurrentViewEntity() == this && HUDview();
    if (!needed)
    {
        drop_shadow_caster();
        return;
    }

    IKinematics* body = smart_cast<IKinematics*>(Visual());
    if (!body)
    {
        drop_shadow_caster();
        return;
    }

    // The caster, the weapon transform and the attachment callbacks all read the actor's pose,
    // and the main pass builds its graph in parallel with the shadow maps. So it is refreshed
    // here instead: once per frame, on the main thread, before any graph is built.
    body->CalculateBones(TRUE);

    const shared_str name = m_sitter ? FigureVisual() : shadow_caster_visual();
    if (name != m_shadow_caster_name)
        drop_shadow_caster();

    const bool made = !m_shadow_caster && name.size();
    if (made)
    {
        m_shadow_caster = GEnv.Render->model_Create(name.c_str());
        m_shadow_caster_name = name;
        bind_shadow_caster(body);
    }
    // The caster's own pose too: left to the first shadow map that drew him, it changed under the rays that had already
    // skinned him, and his shadow lost its body for the frame.
    IKinematics* const caster = smart_cast<IKinematics*>(m_shadow_caster);
    if (caster)
    {
        if (m_sitter)
            m_sitter->Pose(*caster, *body, made);
        caster->CalculateBones(TRUE);
    }

    // The matrices are taken here rather than inside the passes: shadow maps are built from several contexts at once,
    // and the gear rides on the bones just calculated.
    m_shadow_parts.clear();
    SceneParts& parts = m_shadow_parts;
    parts.add(*this, m_shadow_caster ? m_shadow_caster : Visual(), XFORM());
    if (!m_sitter || m_sitter->Armed())
        CInventoryOwner::renderable_Parts(parts);
    else
        CAttachmentOwner::renderable_Parts(parts);
    if (const AttachedVisuals* const attached = attached_visuals())
        attached->Show(*this, parts, 0, true);
    if (m_sitter && caster)
        parts.place([&, part = 0u](Fmatrix& xform) mutable { m_sitter->Place(*caster, *body, XFORM(), part++, xform); });
    if (g_hud_mirror < 0.f)
        parts.place([this](Fmatrix& xform) { mirror(xform, XFORM()); });
}

std::span<const ScenePart> CActor::shadow_parts(const Fvector& source, bool carried_light) const
{
    // A light sitting on the actor itself - the torch above all - cannot be shadowed by the body
    // carrying it, and letting it try only paints the beam with the player's own silhouette.
    //
    // The measure is the body, not Radius(): Radius() is the actor's REACH and grows with the
    // weapon in hand, so with a rifle out it covered nearly two metres and any world light the
    // player walked up to lost his shadow - reported as the shadow from a campfire vanishing on
    // approach. A carried lamp rides the actor's head, about 0.7 m off his centre; a fire he can
    // stand next to is a metre away at the closest its own collision allows.
    constexpr float k_carried_light_r = 0.8f;
    Fvector center;
    Center(center);
    const auto parts = m_shadow_parts.all();
    if (parts.empty() || center.distance_to_sqr(source) < k_carried_light_r * k_carried_light_r)
        return {};

    // A lamp he carries sits among the shadow model's weapon and gear (a glowstick held out, the lighter at the
    // face): a few centimetres off it they blotted out whole faces of its shadow map. The body keeps casting -
    // that shadow on the walls around is the point of the feature.
    return carried_light ? parts.first(1) : parts;
}

void CActor::drop_shadow_caster()
{
    m_shadow_parts.clear();
    m_shadow_caster_name = nullptr;

    if (m_shadow_caster)
    {
        GEnv.Render->model_Delete(m_shadow_caster);
        m_shadow_caster = nullptr;
    }
}
