// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "xms_level_dress.h"
#include "xrEngine/FireLight.h"

#include "ParticlesObject.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/IRenderable.h"
#include "xrEngine/Render.h"
#include "xrEngine/vis_common.h"
#include "xrCDB/ISpatial.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/SkeletonMotionDefs.hpp"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/RenderVisual.h"

// One model: a renderable of its own in the spatial tree, so the sectors, the shadows and the
// lighting of the level take it like any object.
class XmsLevelDress::Model final : public SpatialBase, public RenderableBase
{
public:
    XMS::LevelModel decl;
    Model* parent{};
    u16 bone{BI_NONE};
    float radius{1.f};
    // the bones' matrices of the bind pose, for an animated model that plays no motion
    xr_vector<Fmatrix> bind;

    explicit Model(const XMS::LevelModel& d) : SpatialBase(g_pGamePersistent->SpatialSpace), decl(d)
    {
        renderable.pROS_Allowed = true;
        renderable.xform.identity();
        spatial.type = 0;
    }
    ~Model() override
    {
        if (spatial.type)
            spatial_unregister();
        if (!bind.empty())
            if (IKinematics* k = renderable.visual->dcast_PKinematics())
                for (u16 i = 0; i < k->LL_BoneCount(); ++i)
                    k->LL_GetBoneInstance(i).reset_callback();
    }

    // An animated model that plays no motion stands in its bind pose: without a motion its bones
    // have no keys at all, and every bone would fall into the model's root.
    void HoldBindPose(IKinematics& k)
    {
        k.LL_GetBindTransform(bind);
        for (u16 i = 0; i < k.LL_BoneCount(); ++i)
            k.LL_GetBoneInstance(i).set_callback(bctCustom,
                [](CBoneInstance* b) { b->mTransform = *static_cast<const Fmatrix*>(b->callback_param()); }, &bind[i], TRUE);
    }

    IRenderable* dcast_Renderable() override { return this; }
    bool renderable_ShadowGenerate() override { return true; }
    bool renderable_ShadowReceive() override { return true; }
    void renderable_Render(u32 context_id, IRenderable* root) override
    {
        GEnv.Render->add_Visual(context_id, root, renderable.visual, renderable.xform);
    }

    // Its place on the level, or on its parent's bone, the parent's bones of this frame.
    void Place()
    {
        Fmatrix local, scale;
        local.setHPB(decl.rotation.x, decl.rotation.y, decl.rotation.z);
        local.c.set(decl.position);
        scale.scale(decl.scale, decl.scale, decl.scale);
        local.mulB_43(scale);
        if (parent && parent->renderable.visual && bone != BI_NONE)
        {
            IKinematics* k = parent->renderable.visual->dcast_PKinematics();
            Fmatrix on_bone;
            on_bone.mul_43(parent->renderable.xform, k->LL_GetTransform(bone));
            renderable.xform.mul_43(on_bone, local);
        }
        else
            renderable.xform = local;

        const vis_data& v = renderable.visual->getVisData();
        Fvector centre;
        renderable.xform.transform_tiny(centre, v.sphere.P);
        // a motion may carry a limb past the box of the pose the model was made in
        radius = v.sphere.R * decl.scale * 1.5f;
        if (!spatial.type)
        {
            spatial.type = STYPE_RENDERABLE;
            spatial.sphere.set(centre, radius);
            spatial_register();
        }
        else if (!centre.similar(spatial.sphere.P, 0.01f) || !fsimilar(radius, spatial.sphere.R))
        {
            spatial.sphere.set(centre, radius);
            spatial_move();
        }
    }
};

xr_vector<XmsLevelDress*> XmsLevelDress::s_live;

XmsLevelDress::XmsLevelDress() { s_live.push_back(this); }

XmsLevelDress::~XmsLevelDress()
{
    Clear();
    s_live.erase(std::remove(s_live.begin(), s_live.end(), this), s_live.end());
}

void XmsLevelDress::Clear()
{
    for (CParticlesObject*& p : m_particles)
        CParticlesObject::Destroy(p);
    m_particles.clear();
    m_effects.clear();
    m_effects_gone = false;
    m_lights.clear();
    m_fires.clear();
    m_trodden.clear();
    for (SStaticSound& sound : m_sounds)
        sound.m_Source.destroy();
    m_sounds.clear();
    // children first: nothing may point at a model that is gone
    for (auto it = m_models.rbegin(); it != m_models.rend(); ++it)
        xr_delete(*it);
    m_models.clear();
}

void XmsLevelDress::Load(const XMS::LevelThings& things, bool sounds)
{
    Clear();
    if (sounds)
    {
        for (const XMS::LevelSound& s : things.sounds)
        {
            // a sound the game has not is left out: creating it would stop the game
            string_path found;
            if (!FS.exist(found, "$game_sounds$", (s.name + ".ogg").c_str()))
            {
                Msg("! [level things] the sound '%s' is no sound of the game: left out", s.name.c_str());
                continue;
            }
            SStaticSound& made = m_sounds.emplace_back();
            made.m_Source.create(s.name.c_str(), st_Effect, sg_SourceType);
            made.m_Position = s.position;
            made.m_Volume = s.volume;
            made.m_Freq = s.frequency;
            made.m_ActiveTime = s.active;
            made.m_PlayTime = s.play;
            made.m_PauseTime = s.pause;
            made.m_NextTime = 0;
            made.m_StopTime = 0;
        }
    }
    for (const XMS::LevelParticles& p : things.particles)
    {
        Effect& e = m_effects.emplace_back();
        e.name = p.name.c_str();
        e.at.setHPB(p.rotation.x, p.rotation.y, p.rotation.z);
        e.at.c.set(p.position.x, p.position.y + 0.01f, p.position.z);
    }
    PlayEffects();
    for (const XMS::LevelLight& l : things.lights)
    {
        ref_light light = GEnv.Render->light_create();
        light->set_type(l.spot ? IRender_Light::SPOT : IRender_Light::POINT);
        light->set_shadow(l.shadows);
        light->set_position(l.position);
        Fvector right;
        right.crossproduct(Fvector().set(0.f, 1.f, 0.f), l.direction);
        if (right.square_magnitude() < 1e-6f)
            right.set(1.f, 0.f, 0.f);
        right.normalize();
        light->set_rotation(l.direction, right);
        light->set_range(l.range);
        light->set_cone(l.cone);
        light->set_color(l.color.x, l.color.y, l.color.z);
        light->set_active(true);
        if (l.fire)
            m_fires.push_back({light, Fcolor().set(l.color.x, l.color.y, l.color.z, 1.f), l.position, l.range, l.fire_size,
                u32(m_lights.size()) * 0x9e3779b9U ^ u32(s32(l.position.x * 100.f)) ^ u32(s32(l.position.z * 10.f))});
        m_lights.push_back(light);
    }

    for (const XMS::LevelTrodden& t : things.trodden)
    {
        u32 seed = 2166136261U;
        for (const char c : t.name)
            seed = (seed ^ u8(c)) * 16777619U;
        m_trodden.push_back({t, seed ^ u32(s32(t.position.x * 37.f)) ^ (u32(s32(t.position.z * 53.f)) << 8)});
    }

    // A model that hangs on another goes after it, so a frame places the parent first; one whose
    // parent is not there, or is its own descendant, is left out.
    xr_vector<const XMS::LevelModel*> pending;
    for (const XMS::LevelModel& m : things.models)
        pending.push_back(&m);
    const auto find = [&](const xr_string& name) -> Model* {
        for (Model* m : m_models)
            if (!name.empty() && 0 == _stricmp(m->decl.name.c_str(), name.c_str()))
                return m;
        return nullptr;
    };
    for (bool progress = true; progress && !pending.empty();)
    {
        progress = false;
        for (auto it = pending.begin(); it != pending.end();)
        {
            const XMS::LevelModel& d = **it;
            Model* parent = d.parent.empty() ? nullptr : find(d.parent);
            if (!d.parent.empty() && !parent)
            {
                ++it;
                continue;
            }
            it = pending.erase(it);
            progress = true;
            string_path file;
            if (!FS.exist(file, "$game_meshes$", d.visual.c_str(), ".ogf"))
            {
                Msg("! [level things] model [%s]: no mesh [%s], left out", d.name.c_str(), d.visual.c_str());
                continue;
            }
            Model* model = xr_new<Model>(d);
            model->renderable.visual = GEnv.Render->model_Create(d.visual.c_str());
            if (!model->renderable.visual)
            {
                xr_delete(model);
                continue;
            }
            if (parent)
            {
                IKinematics* k = parent->renderable.visual->dcast_PKinematics();
                model->bone = k ? k->LL_BoneID(d.bone.c_str()) : BI_NONE;
                if (model->bone == BI_NONE)
                {
                    Msg("! [level things] model [%s]: [%s] has no bone [%s], left out", d.name.c_str(), d.parent.c_str(),
                        d.bone.c_str());
                    xr_delete(model);
                    continue;
                }
                model->parent = parent;
            }
            IKinematicsAnimated* a = model->renderable.visual->dcast_PKinematicsAnimated();
            bool plays = false;
            if (!d.motion.empty())
            {
                // (the engine keeps motion names in lower case: a name is the same motion in any case)
                string256 cycle;
                xr_strcpy(cycle, d.motion.c_str());
                const MotionID motion = a ? a->ID_Cycle_Safe(xr_strlwr(cycle)) : MotionID();
                if (motion)
                {
                    // at its full weight from the first frame: a cycle that stands for good has nothing to blend
                    // in from, and a motion whose blend-in rate is 0 would never come in at all. A motion of the whole
                    // body plays on every part and hands back no blend of its own: its blends are the parts'.
                    // It loops whatever its file says: an animation point's idle stops at its end for the NPC's
                    // scripts to pick the next one, and nobody picks one for a model of the level.
                    CMotionDef* def = a->LL_GetMotionDef(motion);
                    if (def->StopAtEnd())
                        Msg("* [level things] model [%s]: [%s] stops at its end in its file, the level loops it",
                            d.name.c_str(), d.motion.c_str());
                    a->LL_PlayCycle(def->bone_or_part, motion, FALSE, def->Accrue(), def->Falloff(), def->Speed(), FALSE,
                        nullptr, nullptr);
                    for (u32 part = 0; part < MAX_PARTS; ++part)
                        for (u32 i = 0, n = a->LL_PartBlendsCount(part); i < n; ++i)
                            if (CBlend* blend = a->LL_PartBlend(part, i))
                            {
                                blend->speed = d.speed;
                                plays = true;
                            }
                }
                else
                    Msg("! [level things] model [%s]: no motion [%s] in [%s], it stands still", d.name.c_str(),
                        d.motion.c_str(), d.visual.c_str());
            }
            if (a && !plays)
                model->HoldBindPose(*model->renderable.visual->dcast_PKinematics());
            m_models.push_back(model);
        }
    }
    for (const XMS::LevelModel* d : pending)
        Msg("! [level things] model [%s]: no model [%s] to hang on, left out", d->name.c_str(), d->parent.c_str());
    Update();
}

void XmsLevelDress::PlayEffects()
{
    const Fvector still = {0.f, 0.f, 0.f};
    for (const Effect& e : m_effects)
    {
        CParticlesObject* effect = CParticlesObject::Create(e.name.c_str(), FALSE, false);
        effect->UpdateParent(e.at, still);
        effect->Play(false);
        m_particles.push_back(effect);
    }
    m_effects_gone = false;
}

void XmsLevelDress::LetEffectsGo()
{
    for (CParticlesObject*& p : m_particles)
        CParticlesObject::Destroy(p);
    m_particles.clear();
    m_effects_gone = !m_effects.empty();
}

void XmsLevelDress::Update()
{
    if (m_effects_gone)
        PlayEffects();
    for (const Fire& f : m_fires)
    {
        const FireLightState s = FireLight(Device.fTimeGlobal, f.seed, f.size);
        Fcolor c = f.color;
        FireLightTint(c, s);
        f.light->set_color(c);
        f.light->set_range(f.range * s.reach);
        f.light->set_position(Fvector().add(f.position, s.offset));
    }
    for (Model* m : m_models)
    {
        // the motion's time and weight of this frame, then its bones: a child hangs on them, and the renderer finds
        // them done. Nothing else moves a model of its own on: a cycle that is not updated stays at no weight at all.
        if (IKinematicsAnimated* a = m->renderable.visual->dcast_PKinematicsAnimated())
            a->UpdateTracks();
        if (IKinematics* k = m->renderable.visual->dcast_PKinematics())
            k->CalculateBones(TRUE);
        m->Place();
    }
}

void XmsLevelDress::UpdateSounds(u32 day_ms)
{
    for (SStaticSound& sound : m_sounds)
        sound.Update(day_ms, Device.dwTimeGlobal);
}

void XmsLevelDress::Describe() const
{
    Msg("* level dress: %u effects, %u lights, %u models, %u sounds, %u patches of trodden snow of its own",
        u32(m_particles.size()), u32(m_lights.size()), u32(m_models.size()), u32(m_sounds.size()), u32(m_trodden.size()));
    for (const Model* m : m_models)
    {
        const Fvector& at = m->renderable.xform.c;
        Msg("*   model %s: %s at %.2f %.2f %.2f%s%s%s", m->decl.name.c_str(), m->decl.visual.c_str(), at.x, at.y, at.z,
            m->decl.motion.empty() ? "" : ", plays ", m->decl.motion.c_str(), m->parent ? ", hangs on a bone" : "");
    }
}
