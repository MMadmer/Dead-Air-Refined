#include "StdAfx.h"
#include "place/BreakableObject.h"
#include "object/debris.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrPhysics/IPHStaticGeomShell.h"
#include "xrPhysics/PhysicsShell.h"

#include "xrEngine/xr_collide_form.h"
#include "Include/xrRender/Kinematics.h"
#include "object/debris_body.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/Level.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\panes.ltx
struct Panes
{
    float weighs_more, pushed_within;
    Fvector2 pushed;
    float taken_along;

    void Read(const Tuning::Section& in)
    {
        in(weighs_more, "weighs_more", 0.001f);
        in(pushed_within, "pushed_within");
        in(pushed, "pushed", 0.f, 1e6f);
        in(taken_along, "taken_along");
    }
};
const Tuning::Table<Panes> g_panes{"engine_panes"};
} // namespace

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CBreakableObject::CBreakableObject() { Init(); }
CBreakableObject::~CBreakableObject() {}
void CBreakableObject::Load(LPCSTR section)
{
    inherited::Load(section);
    m_remove_time = pSettings->r_float(section, "remove_time");
    m_health_threshhold = pSettings->r_float(section, "hit_break_threthhold");
    m_damage_threshold = pSettings->r_float(section, "collision_break_threthhold");
    m_immunity_factor = pSettings->r_float(section, "immunity_factor");
}

bool CBreakableObject::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeObjectBreakable* obj = smart_cast<CSE_ALifeObjectBreakable*>(e);
    R_ASSERT(obj);
    inherited::net_Spawn(DC);
    VERIFY(!CForm);
    CForm = xr_new<CCF_Skeleton>(this);
    // set bone id
    R_ASSERT(Visual() && smart_cast<IKinematics*>(Visual()));
    fHealth = obj->m_health;
    processing_deactivate();
    setVisible(TRUE);
    setEnabled(TRUE);
    CreateUnbroken();
    return (TRUE);
}

void CBreakableObject::enable_notificate()
{
    if (b_resived_damage)
        ProcessDamage();
}

void CBreakableObject::Hit(SHit* pHDS)
{
    if (m_broken || !BreaksFrom(*pHDS))
        return;
    m_broken = true;
    DestroyUnbroken();
    Shatter(*pHDS);
    setVisible(FALSE);
    setEnabled(FALSE);
    DestroyObject();
}

void CBreakableObject::net_Export(NET_Packet& P) { VERIFY(true); }
bool CBreakableObject::UsedAI_Locations() { return (FALSE); }
void CBreakableObject::CreateUnbroken()
{
    m_pUnbrokenObject = P_BuildStaticGeomShell((this), BreakableObjectCollisionCallback);
}
void CBreakableObject::DestroyUnbroken()
{
    DestroyStaticGeomShell(m_pUnbrokenObject);
}

void CBreakableObject::net_Destroy()
{
    DestroyUnbroken();
    inherited::net_Destroy();
    xr_delete(CForm);
    Init();
    GEnv.Render->model_Delete(renderable.visual, TRUE);
    cNameVisual_set("");
}
// Every shard flies its own way; the hit pushes the one it met, a blast all of them, and a body takes them along.
void CBreakableObject::Shatter(const SHit& hit)
{
    const bool blast = hit.hit_type == ALife::eHitTypeExplosion;
    const bool one = !blast && hit.impulse > EPS && hit.boneID != BI_NONE;
    Fvector struck{};
    if (one)
    {
        IKinematics& bones = *PKinematics(Visual());
        bones.CalculateBones(TRUE);
        Fmatrix bone;
        bone.mul_43(XFORM(), bones.LL_GetTransform(hit.boneID));
        bone.transform_tiny(struck, hit.p_in_bone_space);
    }

    debris::Broken broken;
    broken.model = cNameVisual();
    broken.place = XFORM();
    broken.lifetime = m_remove_time;
    broken.mass_scale = g_panes->weighs_more;
    debris::fall_apart(broken, [&](debris::Body& body, u16 shard, u32 shards) {
        Fvector point, impulse;
        point.random_point(g_panes->pushed_within * body.radius()).add(body.place.c);
        impulse.random_dir().mul(Random.randF(g_panes->pushed.x, g_panes->pushed.y));
        body.push(point, impulse);
        if (blast)
        {
            Fvector out = body.across();
            if (out.dotproduct(hit.dir) < 0.f)
                out.invert();
            body.push(body.place.c, out.mul(hit.impulse / float(shards)));
        }
        else if (one && shard == hit.boneID)
            body.push(struck, Fvector().mul(hit.dir, hit.impulse));
        else if (!one && hit.hit_type == ALife::eHitTypeStrike)
            body.velocity.mad(hit.dir, g_panes->taken_along);
    });
}

void CBreakableObject::CollisionHit(u16 source_id, u16 bone_id, float c_damage, const Fvector& dir, Fvector& pos)
{
    VERIFY(source_id == u16(-1));
    VERIFY(bone_id == u16(-1));
    VERIFY(m_pUnbrokenObject);

    if (m_damage_threshold < c_damage && m_max_frame_damage < c_damage)
    {
        b_resived_damage = true;
        m_max_frame_damage = c_damage;
        m_contact_damage_pos.set(pos);
        m_contact_damage_dir.set(dir);
    }
}

void CBreakableObject::ProcessDamage()
{
    SHit HS;
    HS.whoID = (ID());
    HS.weaponID = (ID());
    HS.dir = (m_contact_damage_dir);
    HS.power = (m_max_frame_damage);
    HS.boneID = (PKinematics(Visual())->LL_GetBoneRoot());
    HS.p_in_bone_space = (m_contact_damage_pos);
    HS.impulse = (0.f);
    HS.hit_type = (ALife::eHitTypeStrike);
    Level().Post(GameEvent::Hit(ID(), HS));

    m_max_frame_damage = 0.f;
    b_resived_damage = false;
}
bool CBreakableObject::BreaksFrom(const SHit& hit)
{
    if (hit.hit_type == ALife::eHitTypeStrike)
        return true;
    if (hit.damage() > m_health_threshhold)
        fHealth -= hit.damage() * m_immunity_factor;
    return fHealth <= 0.f;
}

void CBreakableObject::Init()
{
    fHealth = 1.f;
    m_pUnbrokenObject = nullptr;
    m_broken = false;
    m_max_frame_damage = 0.f;
    b_resived_damage = false;
}
