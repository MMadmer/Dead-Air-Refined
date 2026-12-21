// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "xms_level_dress.h"

#include "ParticlesObject.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/IRenderable.h"
#include "xrEngine/Render.h"
#include "xrEngine/vis_common.h"
#include "xrCDB/ISpatial.h"
#include "Include/xrRender/Kinematics.h"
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

XmsLevelDress::~XmsLevelDress() { Clear(); }

void XmsLevelDress::Clear()
{
    for (CParticlesObject*& p : m_particles)
        CParticlesObject::Destroy(p);
    m_particles.clear();
    m_lights.clear();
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
    const Fvector still = {0.f, 0.f, 0.f};
    for (const XMS::LevelParticles& p : things.particles)
    {
        Fmatrix at;
        at.setHPB(p.rotation.x, p.rotation.y, p.rotation.z);
        at.c.set(p.position.x, p.position.y + 0.01f, p.position.z);
        CParticlesObject* effect = CParticlesObject::Create(p.name.c_str(), FALSE, false);
        effect->UpdateParent(at, still);
        effect->Play(false);
        m_particles.push_back(effect);
    }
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
        m_lights.push_back(light);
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
                const MotionID motion = a ? a->ID_Cycle_Safe(d.motion.c_str()) : MotionID();
                if (motion)
                {
                    if (CBlend* blend = a->PlayCycle(motion))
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

void XmsLevelDress::Update()
{
    for (Model* m : m_models)
    {
        // the bones of this frame first: a child hangs on them, and the renderer finds them done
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
    Msg("* level dress: %u effects, %u lights, %u models, %u sounds of its own", u32(m_particles.size()),
        u32(m_lights.size()), u32(m_models.size()), u32(m_sounds.size()));
    for (const Model* m : m_models)
    {
        const Fvector& at = m->renderable.xform.c;
        Msg("*   model %s: %s at %.2f %.2f %.2f%s%s%s", m->decl.name.c_str(), m->decl.visual.c_str(), at.x, at.y, at.z,
            m->decl.motion.empty() ? "" : ", plays ", m->decl.motion.c_str(), m->parent ? ", hangs on a bone" : "");
    }
}
