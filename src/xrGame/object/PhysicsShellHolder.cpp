#include "pch_script.h"

#include "object/PhysicsShellHolder.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/ph_shell_interface.h"
#include "Include/xrRender/Kinematics.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "object/Level.h"
#include "xrPhysics/PHCommander.h"
#include "xrPhysics/PHScriptCall.h"
#include "object/da_snow_deformers.h"

#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/IActivationShape.h"

#include "object/CharacterPhysicsSupport.h"
#include "object/PHMovementControl.h"
#include "object/physics_shell_animated.h"
#include "xrPhysics/IPhysicsShell.h"
#include "base/Hit.h"
#include "object/parts/object_parts.h"
#include "object/PHSoundPlayer.h"
#include "base/save_bytes.h"
#include "xrPhysics/icollisiondamagereceiver.h"
#include "xrPhysics/PHNetState.h"
#include "xrPhysics/PHSynchronize.h"
#include "alife/xrServer_Object_Base.h"

#ifdef DEBUG
#include "xrEngine/ObjectDump.h"

#include <algorithm>
#endif

CPhysicsShellHolder::CPhysicsShellHolder()
{
    init();
}

CPhysicsShellHolder::~CPhysicsShellHolder()
{
    VERIFY(!m_pPhysicsShell);
    xr_delete(m_phSoundPlayer);
    destroy_physics_shell(m_pPhysicsShell);
}

const IObjectPhysicsCollision* CPhysicsShellHolder::physics_collision()
{
    CCharacterPhysicsSupport* char_support = character_physics_support();
    if (char_support)
        char_support->create_animation_collision();
    return this;
}
const IPhysicsShell* CPhysicsShellHolder::physics_shell() const
{
    if (m_pPhysicsShell)
        return m_pPhysicsShell;
    const CCharacterPhysicsSupport* char_support = character_physics_support();
    if (!char_support || !char_support->animation_collision())
        return nullptr;
    return char_support->animation_collision()->shell();
}

IPhysicsShell* CPhysicsShellHolder::physics_shell() { return m_pPhysicsShell; }
const IPhysicsElement* CPhysicsShellHolder::physics_character() const
{
    const CCharacterPhysicsSupport* char_support = character_physics_support();
    if (!char_support)
        return nullptr;
    const CPHMovementControl* mov = character_physics_support()->movement();
    VERIFY(mov);
    return mov->IElement();
}
void CPhysicsShellHolder::net_Destroy()
{
    // remove calls
    CPHSriptReqGObjComparer cmpr(ID());
    Level().ph_commander_scripts().remove_calls(&cmpr);
    //удалить партиклы из ParticlePlayer
    CParticlesPlayer::net_DestroyParticles();
    CCharacterPhysicsSupport* char_support = character_physics_support();
    if (char_support)
        char_support->destroy_imotion();
    if (m_long_skeleton)
    {
        SaveComponents::detach(*m_long_skeleton);
        m_long_skeleton.reset();
    }
    inherited::net_Destroy();
    b_sheduled = false;

    deactivate_physics_shell();
    xr_delete(m_pPhysicsShell);
}

enum EEnableState { stEnable = 0, stDisable, stNotDefitnite }; // stNotDefitnite? Possibly mistaken name
static u8 st_enable_state = (u8)stNotDefitnite;
bool CPhysicsShellHolder::net_Spawn(CSE_Abstract* DC)
{
    CParticlesPlayer::net_SpawnParticles();
    st_enable_state = (u8)stNotDefitnite;
    b_sheduled = true;
    BOOL ret = inherited::net_Spawn(DC); // load
    attach_long_skeleton();
    // create_physic_shell			();
    if (PPhysicsShell() && PPhysicsShell()->isFullActive())
    {
        PPhysicsShell()->GetGlobalTransformDynamic(&XFORM());
        PPhysicsShell()->mXFORM = XFORM();
        switch (EEnableState(st_enable_state))
        {
        case stEnable: PPhysicsShell()->Enable(); break;
        case stDisable: PPhysicsShell()->Disable(); break;
        case stNotDefitnite:; break;
        }
        ApplySpawnIniToPhysicShell(pSettings, PPhysicsShell(), false);

        st_enable_state = (u8)stNotDefitnite;
    }
    return ret;
}

void CPhysicsShellHolder::PHHit(SHit& H)
{
    if (H.phys_impulse() > 0)
        if (m_pPhysicsShell)
            m_pPhysicsShell->applyHit(H.bone_space_position(), H.direction(), H.phys_impulse(), H.bone(), H.type());
}

void CPhysicsShellHolder::Hit(SHit* pHDS)
{
    bool const is_special_burn_hit_2_self = (pHDS->who == this) && (pHDS->boneID == BI_NONE) &&
        ((pHDS->hit_type == ALife::eHitTypeBurn) || (pHDS->hit_type == ALife::eHitTypeLightBurn));
    if (!is_special_burn_hit_2_self)
    {
        PHHit(*pHDS);
    }
}

void CPhysicsShellHolder::create_physic_shell()
{
    VERIFY(!m_pPhysicsShell);
    IPhysicShellCreator* shell_creator = smart_cast<IPhysicShellCreator*>(this);
    if (shell_creator)
        shell_creator->CreatePhysicsShell();
}

void CPhysicsShellHolder::init()
{
    m_pPhysicsShell = nullptr;
    m_phSoundPlayer = xr_new<CPHSoundPlayer>(this);
    b_sheduled = false;
}

bool CPhysicsShellHolder::has_shell_collision_place(const CPhysicsShellHolder* obj) const
{
    if (character_physics_support())
        return character_physics_support()->has_shell_collision_place(obj);
    return false;
}
void CPhysicsShellHolder::on_child_shell_activate(CPhysicsShellHolder* obj)
{
    if (character_physics_support())
        character_physics_support()->on_child_shell_activate(obj);
}

void CPhysicsShellHolder::correct_spawn_pos()
{
    VERIFY(PPhysicsShell());

    if (H_Parent())
    {
        CPhysicsShellHolder* P = smart_cast<CPhysicsShellHolder*>(H_Parent());
        if (P && P->has_shell_collision_place(this))
            return;
    }

    Fvector size;
    Fvector c;
    get_box(PPhysicsShell(), XFORM(), size, c);

    R_ASSERT2(_valid(c), make_string("object: %s model: %s ", cName().c_str(), cNameVisual().c_str()));
    R_ASSERT2(_valid(size), make_string("object: %s model: %s ", cName().c_str(), cNameVisual().c_str()));
    R_ASSERT2(_valid(XFORM()), make_string("object: %s model: %s ", cName().c_str(), cNameVisual().c_str()));

    Fvector ap;
    ActivateShapePhysShellHolder(*this, XFORM(), size, c, ap);

    Fmatrix trans;
    trans.identity();
    trans.c.sub(ap, c);
    PPhysicsShell()->TransformPosition(trans);
    PPhysicsShell()->GetGlobalTransformDynamic(&XFORM());
}

void CPhysicsShellHolder::activate_physic_shell()
{
    VERIFY(!m_pPhysicsShell);
    create_physic_shell();
    Fvector l_fw, l_up;
    l_fw.set(XFORM().k);
    l_up.set(XFORM().j);
    l_fw.mul(2.f);
    l_up.mul(2.f);

    Fmatrix l_p1, l_p2;
    l_p1.set(XFORM());
    l_p2.set(XFORM());
    l_fw.mul(2.f);
    l_p2.c.add(l_fw);

    m_pPhysicsShell->Activate(l_p1, 0, l_p2);
    if (H_Parent() && H_Parent()->Visual())
    {
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones_Invalidate();
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones(TRUE);
    }
    smart_cast<IKinematics*>(Visual())->CalculateBones_Invalidate();
    smart_cast<IKinematics*>(Visual())->CalculateBones(TRUE);
    correct_spawn_pos();

    m_pPhysicsShell->set_LinearVel(std::exchange(m_launch_velocity, std::nullopt).value_or(l_fw));
    m_pPhysicsShell->GetGlobalTransformDynamic(&XFORM());

    if (H_Parent() && H_Parent()->Visual())
    {
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones_Invalidate();
        smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones(TRUE);
    }
    CPhysicsShellHolder* P = smart_cast<CPhysicsShellHolder*>(H_Parent());
    if (P)
        P->on_child_shell_activate(this);
    if (ObjectParts* const own = parts())
        own->body_made(*m_pPhysicsShell);
}

void CPhysicsShellHolder::setup_physic_shell()
{
    VERIFY(!m_pPhysicsShell);
    create_physic_shell();
    m_pPhysicsShell->Activate(XFORM(), 0, XFORM());
    smart_cast<IKinematics*>(Visual())->CalculateBones_Invalidate();
    smart_cast<IKinematics*>(Visual())->CalculateBones(TRUE);

    ApplySpawnIniToPhysicShell(spawn_ini(), PPhysicsShell(), false);
    correct_spawn_pos();
    m_pPhysicsShell->GetGlobalTransformDynamic(&XFORM());
    if (ObjectParts* const own = parts())
        own->body_made(*m_pPhysicsShell);
}

void CPhysicsShellHolder::deactivate_physics_shell() { destroy_physics_shell(m_pPhysicsShell); }
void CPhysicsShellHolder::PHSetMaterial(u16 m)
{
    if (m_pPhysicsShell)
        m_pPhysicsShell->SetMaterial(m);
}

void CPhysicsShellHolder::PHSetMaterial(LPCSTR m)
{
    if (m_pPhysicsShell)
        m_pPhysicsShell->SetMaterial(m);
}

void CPhysicsShellHolder::PHGetLinearVell(Fvector& velocity)
{
    if (!m_pPhysicsShell)
    {
        velocity.set(0, 0, 0);
        return;
    }
    m_pPhysicsShell->get_LinearVel(velocity);
}

void CPhysicsShellHolder::PHSetLinearVell(Fvector& velocity)
{
    if (!m_pPhysicsShell)
    {
        return;
    }
    m_pPhysicsShell->set_LinearVel(velocity);
}

f32 CPhysicsShellHolder::GetMass() { return m_pPhysicsShell ? m_pPhysicsShell->getMass() : 0; }
u16 CPhysicsShellHolder::PHGetSyncItemsNumber()
{
    if (m_pPhysicsShell)
        return m_pPhysicsShell->get_ElementsNumber();
    else
        return 0;
}

CPHSynchronize* CPhysicsShellHolder::PHGetSyncItem(u16 item)
{
    if (m_pPhysicsShell)
        return m_pPhysicsShell->get_ElementSync(item);
    else
        return nullptr;
}

void CPhysicsShellHolder::OnChangeVisual()
{
    inherited::OnChangeVisual();

    if (!renderable.visual)
    {
        CCharacterPhysicsSupport* char_support = character_physics_support();
        if (char_support)
            char_support->destroy_imotion();

        VERIFY(!character_physics_support() || !character_physics_support()->is_interactive_motion());
        if (m_pPhysicsShell)
            m_pPhysicsShell->Deactivate();
        xr_delete(m_pPhysicsShell);
        VERIFY(!m_pPhysicsShell);
    }
}

void CPhysicsShellHolder::UpdateCL()
{
    inherited::UpdateCL();
    //обновить присоединенные партиклы
    UpdateParticles();
}
float CPhysicsShellHolder::EffectiveGravity() { return physics_world()->Gravity(); }
void CPhysicsShellHolder::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    u8 enable_state = (u8)stNotDefitnite;
    if (PPhysicsShell() && PPhysicsShell()->isActive())
    {
        enable_state = u8(PPhysicsShell()->isEnabled() ? stEnable : stDisable);
    }
    output_packet.w_u8(enable_state);
}

void CPhysicsShellHolder::load(IReader& input_packet)
{
    inherited::load(input_packet);
    st_enable_state = input_packet.r_u8();
}

void CPhysicsShellHolder::LongSkeleton::save_state(SaveComponents::Writer& record) const
{
    const IKinematics* const model = smart_cast<IKinematics*>(m_holder.Visual());
    const BoneSet shown = model ? model->LL_GetBonesVisible() : saved;
    for (u32 word = 1; word < BoneSet::capacity / 64; ++word)
        record.write(shown.word(word));
}

void CPhysicsShellHolder::LongSkeleton::load_state(SaveComponents::Reader& record, u16)
{
    BoneSet shown;
    for (u32 word = 1; word < BoneSet::capacity / 64; ++word)
        shown.set_word(word, record.read<u64>());
    if (!record.good())
        return;
    saved = shown;
    known = true;
}

void CPhysicsShellHolder::attach_long_skeleton()
{
    const IKinematics* const model = smart_cast<IKinematics*>(Visual());
    if (m_long_skeleton || !model || model->LL_BoneCount() <= 64)
        return;
    m_long_skeleton = xr_make_unique<LongSkeleton>(*this);
    SaveComponents::attach(SaveComponents::ShownBones, ID(), cNameSect().c_str(), *m_long_skeleton);
}

void CPhysicsShellHolder::LoadBonesVisible(IKinematics& model, const u64 saved)
{
    // The object's own record is read before it has spawned.
    attach_long_skeleton();
    if (!m_long_skeleton || !m_long_skeleton->known)
    {
        model.LL_LoadBonesVisible(saved);
        return;
    }
    BoneSet shown = m_long_skeleton->saved;
    shown.set_word(0, saved);
    model.LL_SetBonesVisible(shown);
}

void CPhysicsShellHolder::PHSaveState(NET_Packet& P)
{
    IKinematics* K = smart_cast<IKinematics*>(Visual());

    if (K)
    {
        P.w_u64(K->LL_GetBonesVisible().word(0));
        P.w_u16(K->LL_GetBoneRoot());
    }
    else
    {
        P.w_u64(u64(-1));
        P.w_u16(0);
    }
    /////////////////////////////
    Fvector min, max;

    min.set(flt_max, flt_max, flt_max);
    max.set(-flt_max, -flt_max, -flt_max);
    /////////////////////////////////////

    u16 bones_number = PHGetSyncItemsNumber();
    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        PHGetSyncItem(i)->get_State(state);
        Fvector& p = state.position;
        if (p.x < min.x)
            min.x = p.x;
        if (p.y < min.y)
            min.y = p.y;
        if (p.z < min.z)
            min.z = p.z;

        if (p.x > max.x)
            max.x = p.x;
        if (p.y > max.y)
            max.y = p.y;
        if (p.z > max.z)
            max.z = p.z;
    }

    min.sub(2.f * EPS_L);
    max.add(2.f * EPS_L);

    VERIFY(!min.similar(max));
    P.w_vec3(min);
    P.w_vec3(max);

    P.w_u16(bones_number);

    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        PHGetSyncItem(i)->get_State(state);
        state.net_Save(P, min, max);
    }
}
void CPhysicsShellHolder::PHLoadState(IReader& P)
{
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    //	P.r_u8 (lflags.flags);
    if (K)
    {
        LoadBonesVisible(*K, P.r_u64());
        K->LL_SetBoneRoot(P.r_u16());
    }

    Fvector min = P.r_vec3();
    Fvector max = P.r_vec3();

    VERIFY(!min.similar(max));

    u16 bones_number = P.r_u16();
    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        state.net_Load(P, min, max);
        // The states of another model fit nothing here; the item then lies as its shell was built.
        if (bones_number == PHGetSyncItemsNumber())
            PHGetSyncItem(i)->set_State(state);
    }
}

bool CPhysicsShellHolder::register_schedule() const { return (b_sheduled); }
void CPhysicsShellHolder::on_physics_disable()
{
    // Come to rest: a corpse, loot, a prop leaves its footprint in the snow instead of lying buried.
    da_snow_deform_settled(*this);
}

Fmatrix& CPhysicsShellHolder::ObjectXFORM() { return XFORM(); }
Fvector& CPhysicsShellHolder::ObjectPosition() { return Position(); }
LPCSTR CPhysicsShellHolder::ObjectName() const { return cName().c_str(); }
LPCSTR CPhysicsShellHolder::ObjectNameVisual() const { return cNameVisual().c_str(); }
LPCSTR CPhysicsShellHolder::ObjectNameSect() const { return cNameSect().c_str(); }
bool CPhysicsShellHolder::ObjectGetDestroy() const { return CGameObject::getDestroy(); }
ICollisionHitCallback* CPhysicsShellHolder::ObjectGetCollisionHitCallback() { return get_collision_hit_callback(); }
u16 CPhysicsShellHolder::ObjectID() const { return ID(); }

IGameObject* CPhysicsShellHolder::IObject() //--#SM+#--
{
    return smart_cast<IGameObject*>(this);
}

ICollisionForm* CPhysicsShellHolder::ObjectCollisionModel()
{
    return CForm; // XXX: use ICollidable::GetCForm() instead
}

IKinematics* CPhysicsShellHolder::ObjectKinematics()
{
    IRenderVisual* const visual = Visual();
    return visual ? visual->dcast_PKinematics() : nullptr;
}
IDamageSource* CPhysicsShellHolder::ObjectCastIDamageSource() { return cast_IDamageSource(); }
void CPhysicsShellHolder::ObjectProcessingDeactivate() { processing_deactivate(); }
void CPhysicsShellHolder::ObjectProcessingActivate() { processing_activate(); }
void CPhysicsShellHolder::ObjectSpatialMove() { spatial_move(); }
CPhysicsShell*& CPhysicsShellHolder::ObjectPPhysicsShell() { return PPhysicsShell(); }
bool CPhysicsShellHolder::has_parent_object() { return !!H_Parent(); }
IPHCapture* CPhysicsShellHolder::PHCapture()
{
    CCharacterPhysicsSupport* ph_sup = character_physics_support();
    if (!ph_sup)
        return nullptr;
    CPHMovementControl* mov = ph_sup->movement();
    if (!mov)
        return nullptr;
    return mov->PHCapture();
}
bool CPhysicsShellHolder::IsInventoryItem() { return !!cast_inventory_item(); }
bool CPhysicsShellHolder::IsActor() { return !!cast_actor(); }
bool CPhysicsShellHolder::IsCollideWithBullets() { return true; }

void CPhysicsShellHolder::HideAllWeapons(bool /*hide*/) {}

ICollisionDamageReceiver* CPhysicsShellHolder::ObjectPhCollisionDamageReceiver() { return PHCollisionDamageReceiver(); }
void CPhysicsShellHolder::BonceDamagerCallback(float& damage_factor)
{
    CCharacterPhysicsSupport* phs = character_physics_support();
    if (phs->IsSpecificDamager())
        damage_factor = phs->BonceDamageFactor();
}

namespace
{
// A model is listed by its name or by a folder it lies in.
bool is_look_carried(const shared_str& look)
{
    constexpr pcstr carried = "ph_capture_visuals";
    if (look.empty() || !pSettings->section_exist(carried))
        return false;

    string_path path;
    xr_strcpy(path, look.c_str());
    std::replace(path, path + xr_strlen(path), '/', '\\');
    while (!pSettings->line_exist(carried, path))
    {
        char* const folder = strrchr(path, '\\');
        if (!folder)
            return false;
        *folder = '\0';
    }
    return true;
}
} // namespace

bool CPhysicsShellHolder::CanBeCarried() const
{
    if (!m_pPhysicsShell || !m_pPhysicsShell->isActive())
        return false;
    if (m_judged_look != cNameVisual())
    {
        m_judged_look = cNameVisual();
        m_look_carried = is_look_carried(m_judged_look);
    }
    if (!m_look_carried)
        return false;

    for (u16 element = 0; element < m_pPhysicsShell->get_ElementsNumber(); ++element)
    {
        if (m_pPhysicsShell->get_ElementByStoreOrder(element)->isFixed())
            return false;
    }
    return true;
}

#ifdef DEBUG
std::string CPhysicsShellHolder::dump(EDumpType type) const
{
    switch (type)
    {
    case EDumpType::Base: return dbg_object_base_dump_string(this); break;
    case EDumpType::Poses: return dbg_object_poses_dump_string(this); break;
    case EDumpType::Geometry: return dbg_object_visual_geom_dump_string(this); break;
    case EDumpType::Properties: return dbg_object_props_dump_string(this); break;
    case EDumpType::Full: return dbg_object_full_dump_string(this); break;
    case EDumpType::FullCapped: return dbg_object_full_capped_dump_string(this); break;
    default: NODEFAULT; return std::string("fail!");
    }
}
#endif
