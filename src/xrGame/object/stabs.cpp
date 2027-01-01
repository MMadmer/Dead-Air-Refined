// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/stabs.h"

#include "object/entity_alive.h"
#include "object/gore.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/device.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrCore/Tuning.h"

namespace gore
{
namespace
{
// configs\engine\gore.ltx
struct StabMarks
{
    float worn, by_blade;
    float soaks_from, soaks_lower;
    Fvector2 strike_size;
    u32 beside;
    Fvector2 beside_off, beside_size;
    u32 runs;
    Fvector2 runs_every;
    float runs_down, runs_aside, runs_size, runs_less;
    float at_rest, settles;
    Fvector2 pool_size;

    void Read(const Tuning::Section& in)
    {
        in(worn, "worn");
        in(by_blade, "by_blade");
        in(soaks_from, "soaks_from");
        in(soaks_lower, "soaks_lower");
        in(strike_size, "strike_size");
        in(beside, "beside");
        in(beside_off, "beside_off");
        in(beside_size, "beside_size");
        in(runs, "runs");
        in(runs_every, "runs_every");
        in(runs_down, "runs_down");
        in(runs_aside, "runs_aside");
        in(runs_size, "runs_size");
        in(runs_less, "runs_less");
        in(at_rest, "at_rest");
        in(settles, "settles");
        in(pool_size, "pool_size");
    }
};
const Tuning::Table<StabMarks> g_stab_marks{"engine_gore_stabs"};

float one_of(const Fvector2& between) { return ::Random.randF(between.x, between.y); }

effects::Player* player()
{
    return g_pGamePersistent && g_pGamePersistent->HasEffects() ? &g_pGamePersistent->Effects().player() : nullptr;
}

Fvector aside_of(const Fvector& out)
{
    Fvector aside;
    aside.random_dir();
    return aside.mad(out, -aside.dotproduct(out)).normalize_safe();
}
} // namespace

Stabs::~Stabs() { forget(); }

void Stabs::forget()
{
    if (effects::Player* const of = player())
        for (const Open& open : m_open)
            of->stop(open.effect);
    m_open.clear();
}

std::optional<Fmatrix> Stabs::place_of(const Stab& stab) const
{
    IKinematics* const model = m_body.Visual() ? m_body.Visual()->dcast_PKinematics() : nullptr;
    if (!model || stab.bone >= model->LL_BoneCount() || !model->LL_GetBoneVisible(stab.bone))
        return {};
    const Fmatrix bone = Fmatrix().mul_43(m_body.XFORM(), model->LL_GetTransform(stab.bone));
    Fmatrix place;
    bone.transform_dir(place.k, stab.out);
    place.k.normalize_safe();
    Fvector::generate_orthonormal_basis(place.k, place.j, place.i);
    bone.transform_tiny(place.c, stab.at);
    return place;
}

// It comes by the way the blade has made, not square to the skin, and has to leave what he wears.
Stab Stabs::jet_of(const Stab& stab, const Fmatrix& place, const Fvector& pull) const
{
    const Fvector out = Fvector(place.k).mad(pull, g_stab_marks->by_blade).normalize_safe();
    const Fmatrix bone = Fmatrix().mul_43(m_body.XFORM(), m_body.Visual()->dcast_PKinematics()->LL_GetTransform(stab.bone));
    const Fmatrix to_bone = Fmatrix().invert(bone);
    Stab jet = stab;
    to_bone.transform_tiny(jet.at, Fvector(place.c).mad(out, g_stab_marks->worn));
    to_bone.transform_dir(jet.out, out);
    return jet;
}

// The clothes round the wound, and `lower` under it. Beside a wound of the neck his head may hang over: it is looked for from
// no farther than the clothes are thick, and from farther where the chest comes forward.
void Stabs::soak(const Fmatrix& place, const float size, const float lower) const
{
    const float away = g_stab_marks->soaks_from + lower * g_stab_marks->soaks_lower;
    CEntityAlive::StainWithBlood(m_body, Fvector(place.k).invert(), Fvector(place.c).mad(place.k, away), size);
}

void Stabs::strike(const Stab& stab)
{
    if (const std::optional<Fmatrix> place = place_of(stab))
        soak(*place, one_of(g_stab_marks->strike_size));
}

void Stabs::open(const Stab& stab, const Fvector& pull)
{
    const std::optional<Fmatrix> place = place_of(stab);
    effects::Player* const of = player();
    const Rules& rules = Level().m_gore->rules();
    if (!place || !of || rules.stab.empty() || stab.flow <= 0.f)
        return;
    Open one{.stab = stab, .jet = jet_of(stab, *place, pull), .since = Device.fTimeGlobal, .soaks_at = Device.fTimeGlobal};
    one.effect = of->play(rules.stab.c_str(), {.place = effects::Placement::of(*place_of(one.jet))});
    const float way[]{pull.x, pull.y, pull.z};
    of->set(one.effect, "flow", {&stab.flow, 1});
    of->set(one.effect, "lasts", {&rules.stab_bleeds, 1});
    of->set(one.effect, "pull", way);
    for (u32 i = 0; i < g_stab_marks->beside; ++i)
    {
        Fmatrix beside = *place;
        beside.c.mad(aside_of(place->k), one_of(g_stab_marks->beside_off));
        soak(beside, one_of(g_stab_marks->beside_size) * stab.flow);
    }
    m_open.push_back(one);
}

void Stabs::update()
{
    if (m_open.empty())
        return;
    effects::Player* const of = player();
    const float now = Device.fTimeGlobal;
    const StabMarks& marks = *g_stab_marks;
    std::erase_if(m_open, [&](Open& open) {
        const std::optional<Fmatrix> place = place_of(open.stab);
        const float age = now - open.since;
        if (!of || !place || age > Level().m_gore->rules().stab_bleeds)
        {
            if (of)
                of->stop(open.effect);
            return true;
        }
        of->place(open.effect, effects::Placement::of(*place_of(open.jet)));

        // It runs down him while he stands, and to the ground's side when he lies.
        if (now >= open.soaks_at && open.soaked < marks.runs)
        {
            open.soaks_at = now + one_of(marks.runs_every);
            const float share = float(++open.soaked) / float(marks.runs);
            Fmatrix lower = *place;
            const float down = marks.runs_down * share * open.stab.flow;
            lower.c.y -= down;
            lower.c.mad(aside_of(place->k), marks.runs_aside);
            soak(lower, (marks.runs_size - marks.runs_less * share) * _sqrt(open.stab.flow), down);
        }
        const CPhysicsShell* const shell = m_body.PPhysicsShell();
        if (shell && !open.pooled && age > marks.settles)
        {
            Fvector velocity{};
            shell->get_LinearVel(velocity);
            if (velocity.square_magnitude() < _sqr(marks.at_rest) && Level().m_gore->pools(place->c))
            {
                CEntityAlive::MarkBlood(&m_body, {0.f, -1.f, 0.f}, place->c, one_of(marks.pool_size) * _sqrt(open.stab.flow));
                open.pooled = true;
            }
        }
        return false;
    });
}
} // namespace gore
