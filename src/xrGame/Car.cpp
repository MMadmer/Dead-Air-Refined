#include "StdAfx.h"
#include "Car.h"
//#if 0

#include "ParticlesObject.h"

#ifdef DEBUG
#include "xrEngine/StatGraph.h"
#include "PHDebug.h"
#endif // DEBUG

#include "PHDestroyable.h"

#include "Actor.h"
#include "ActorEffector.h"
#include <cmath>
#include "script_entity_action.h"
#include "Inventory.h"
#include "xrServer_Objects_ALife_Items.h"
#include "Include/xrRender/Kinematics.h"
#include "Level.h"
#include "ui/UIMainIngameWnd.h"
#include "CarWeapon.h"
#include "game_object_space.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include "CharacterPhysicsSupport.h"
#include "car_memory.h"
#include "xrPhysics/IPHWorld.h"
#include "presence.h"
BONE_P_MAP CCar::bone_map = BONE_P_MAP();

CCar::CCar() : SeatHost(*part<Parts::Seats>())
{
    m_memory = nullptr;
    m_driver_anim_type = 0;
    m_exhaust_particles = "vehiclefx" DELIMITER "exhaust_1";

    //у машины слотов в инвентаре нет
    inventory = xr_new<CInventory>(*this);
    inventory->SetSlotsUseful(false);
    m_doors_torque_factor = 2.f;
    b_exploded = false;
    m_car_weapon = nullptr;
#ifdef DEBUG
    InitDebug();
#endif
}

CCar::~CCar()
{
    ClearExhausts();
    xr_delete(inventory);
    xr_delete(m_car_weapon);
    xr_delete(m_memory);
    //	xr_delete			(l_tpEntityAction);
}

void CCar::reinit()
{
    CEntity::reinit();
    CScriptEntity::reinit();
    if (m_memory)
        m_memory->reinit();
}

void CCar::reload(LPCSTR section)
{
    CEntity::reload(section);
    if (m_memory)
        m_memory->reload(section);
}

// Core events
void CCar::Load(LPCSTR section)
{
    inherited::Load(section);
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type |= STYPE_VISIBLEFORAI;

    if (pSettings->line_exist(section, "inv_max_weight"))
        inventory->SetMaxWeight(pSettings->r_float(section, "inv_max_weight"));
}

float CCar::MaxCarryWeight() const { return inventory->GetMaxWeight(); }

bool CCar::net_Spawn(CSE_Abstract* DC)
{
#ifdef DEBUG
    InitDebug();
#endif
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeCar* co = smart_cast<CSE_ALifeCar*>(e);
    BOOL R = inherited::net_Spawn(DC);

    PKinematics(Visual())->CalculateBones_Invalidate();
    PKinematics(Visual())->CalculateBones(TRUE);

    CPHSkeleton::Spawn(e);
    setEnabled(TRUE);
    setVisible(TRUE);
    PKinematics(Visual())->CalculateBones_Invalidate();
    PKinematics(Visual())->CalculateBones(TRUE);
    SetfHealth(co->health);

    if (!g_Alive())
        b_exploded = true;
    else
        b_exploded = false;

    CDamagableItem::RestoreEffect();

    CInifile* pUserData = PKinematics(Visual())->LL_UserData();
    if (pUserData->section_exist("destroyed"))
        CPHDestroyable::Load(pUserData, "destroyed");
    if (pUserData->section_exist("mounted_weapon_definition"))
        m_car_weapon = xr_new<CCarWeapon>(this);

    if (pUserData->section_exist("visual_memory_definition"))
    {
        m_memory = xr_new<car_memory>(this);
        m_memory->reload(pUserData->r_string("visual_memory_definition", "section"));
    }

    return (CScriptEntity::net_Spawn(DC) && R);
}

void CCar::SpawnInitPhysics(CSE_Abstract* D)
{
    CSE_PHSkeleton* so = smart_cast<CSE_PHSkeleton*>(D);
    R_ASSERT(so);
    ParseDefinitions();
    CreateSkeleton(D); // creates m_pPhysicsShell & fill in bone_map
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    K->CalculateBones_Invalidate(); // this need to call callbacks
    K->CalculateBones(TRUE);
    Init(); // the wheels, the exhausts and the doors: from bone_map
    SetDefaultNetState(so);
    CPHUpdateObject::Activate();
}

void CCar::net_Destroy()
{
#ifdef DEBUG
    DBgClearPlots();
#endif
    CScriptEntity::net_Destroy();
    inherited::net_Destroy();
    CExplosive::net_Destroy();
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Deactivate();
        m_pPhysicsShell->ZeroCallbacks();
        xr_delete(m_pPhysicsShell);
    }
    inventory->Clear();
    ClearExhausts();
    m_wheels_map.clear();
    m_exhausts.clear();
    m_exhausts_play = false;
    m_doors.clear();
    m_doors_update.clear();
    CPHUpdateObject::Deactivate();
    CPHSkeleton::RespawnInit();
    m_damage_particles.Clear();
    CPHDestroyable::RespawnInit();
    CPHCollisionDamageReceiver::Clear();
}

void CCar::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    SaveNetState(P);
}

bool CCar::net_SaveRelevant()
{
    return TRUE;
}

void CCar::SaveNetState(NET_Packet& P)
{
    CPHSkeleton::SaveNetState(P);
    P.w_vec3(Position());
    Fvector Angle;
    XFORM().getXYZ(Angle);
    P.w_vec3(Angle);
    {
        xr_map<u16, SDoor>::iterator i, e;
        i = m_doors.begin();
        e = m_doors.end();
        P.w_u16(u16(m_doors.size()));
        for (; i != e; ++i)
            i->second.SaveNetState(P);
    }

    {
        xr_map<u16, SWheel>::iterator i, e;
        i = m_wheels_map.begin();
        e = m_wheels_map.end();
        P.w_u16(u16(m_wheels_map.size()));
        for (; i != e; ++i)
            i->second.SaveNetState(P);
    }
    P.w_float(GetfHealth());
}

void CCar::RestoreNetState(CSE_PHSkeleton* po)
{
    if (!po->_flags.test(CSE_PHSkeleton::flSavedData))
        return;
    CPHSkeleton::RestoreNetState(po);

    CSE_ALifeCar* co = smart_cast<CSE_ALifeCar*>(po);

    // The model may have got or lost some since it was saved.
    for (auto [door, state] = std::tuple{m_doors.begin(), co->door_states.begin()};
        door != m_doors.end() && state != co->door_states.end(); ++door, ++state)
        door->second.RestoreNetState(*state);
    for (auto [wheel, state] = std::tuple{m_wheels_map.begin(), co->wheel_states.begin()};
        wheel != m_wheels_map.end() && state != co->wheel_states.end(); ++wheel, ++state)
        wheel->second.RestoreNetState(*state);
}
void CCar::SetDefaultNetState(CSE_PHSkeleton* po)
{
    if (po->_flags.test(CSE_PHSkeleton::flSavedData))
        return;
    xr_map<u16, SDoor>::iterator i, e;
    i = m_doors.begin();
    e = m_doors.end();
    for (; i != e; ++i)
    {
        i->second.SetDefaultNetState();
    }
}
void CCar::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    if (CPHDestroyable::Destroyed())
        CPHDestroyable::SheduleUpdate(dt);
    else
        CPHSkeleton::Update(dt);

    if (CDelayedActionFuse::isActive() && CDelayedActionFuse::Update(GetfHealth()))
    {
    }
    if (b_exploded && !m_explosion_flags.test(flExploding) && !getEnabled()) //! m_bExploding
        setEnabled(TRUE);
#ifdef DEBUG
    DbgSheduleUpdate();
#endif
}

bool CCar::AlwaysTheCrow() { return (m_car_weapon && m_car_weapon->IsActive()); }
void CCar::UpdateCL()
{
#ifdef DEBUG
    DbgUbdateCl();
#endif
    VisualUpdate();
    inherited::UpdateCL();
    CExplosive::UpdateCL();
    if (m_car_weapon)
    {
        m_car_weapon->UpdateCL();
        if (m_memory)
            m_memory->set_camera(
                m_car_weapon->ViewCameraPos(), m_car_weapon->ViewCameraDir(), m_car_weapon->ViewCameraNorm());
    }
    if (GetScriptControl() && !occupant(SeatRole::Driver))
        ProcessScripts();
}

void CCar::VisualUpdate()
{
    m_pPhysicsShell->InterpolateGlobalTransform(&XFORM());
    if (m_pPhysicsShell->isEnabled())
    {
        const Fbox& box = BoundingBox();
        const Fvector middle = Fvector().add(box.vMin, box.vMax).mul(0.5f);
        Presence body{.object = ID(),
            .kind = Presence::Kind::Vehicle,
            .mass = m_pPhysicsShell->getMass(),
            .breadth = 0.5f * std::min(box.vMax.x - box.vMin.x, box.vMax.z - box.vMin.z),
            .press = 1.15f};
        XFORM().transform_tiny(body.place, {middle.x, box.vMin.y, middle.z});
        presence::tell(body);
    }

    UpdateExhausts();
}

void CCar::renderable_Drawn()
{
    inherited::renderable_Drawn();
    if (m_car_weapon)
        m_car_weapon->Render_internal();
}

void CCar::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);
}

void CCar::OnHUDDraw(SceneParts& /*hands*/)
{
#ifdef DEBUG
    Fvector velocity;
    m_pPhysicsShell->get_LinearVel(velocity);
    UI().Font().pFontStat->SetColor(0xffffffff);
    UI().Font().pFontStat->OutSet(120, 530);
    UI().Font().pFontStat->OutNext("Position:      [%3.2f, %3.2f, %3.2f]", VPUSH(Position()));
    UI().Font().pFontStat->OutNext("Velocity:      [%3.2f]", velocity.magnitude());
#endif
}

void CCar::Hit(SHit* pHDS)
{
    SHit HDS = *pHDS;

    WheelHit(HDS.damage(), HDS.bone(), HDS.hit_type);
    DoorHit(HDS.damage(), HDS.bone(), HDS.hit_type);
    float hitScale = 1.f, woundScale = 1.f;
    if (HDS.hit_type != ALife::eHitTypeStrike)
        CDamageManager::HitScale(HDS.bone(), hitScale, woundScale);
    HDS.power *= GetHitImmunity(HDS.hit_type) * hitScale;

    inherited::Hit(&HDS);
    if (!CDelayedActionFuse::isActive())
    {
        CDelayedActionFuse::CheckCondition(GetfHealth());
    }
    CDamagableItem::HitEffect();
}

void CCar::ChangeCondition(float fDeltaCondition)
{
    CEntity::CalcCondition(-fDeltaCondition);
    CDamagableItem::HitEffect();
    if (!g_Alive() && !AlreadyDie())
        KillEntity(Initiator());
}

void CCar::PHHit(SHit& H)
{
    if (!m_pPhysicsShell)
        return;
    if (chassis().def().steering_wheel == H.bone())
        return;
    if (CPHUpdateObject::IsActive())
    {
        Fvector vimpulse;
        vimpulse.set(H.direction());
        vimpulse.mul(H.phys_impulse());
        vimpulse.y *= GravityFactorImpulse();
        float mag = vimpulse.magnitude();
        if (!fis_zero(mag))
        {
            vimpulse.mul(1.f / mag);
            m_pPhysicsShell->applyHit(H.bone_space_position(), vimpulse, mag, H.bone(), H.type());
        }
    }
    else
    {
        m_pPhysicsShell->applyHit(H.bone_space_position(), H.direction(), H.phys_impulse(), H.bone(), H.type());
    }
}

void CCar::ApplyDamage(u16 level)
{
    CDamagableItem::ApplyDamage(level);
    switch (level)
    {
    case 1: m_damage_particles.Play1(this); break;
    case 2:
    {
        if (!CDelayedActionFuse::isActive())
        {
            CDelayedActionFuse::CheckCondition(GetfHealth());
        }
        m_damage_particles.Play2(this);
    }
    break;
    case 3: SetfFuel(0.f);
    }
}
bool CCar::is_Door(u16 id, xr_map<u16, SDoor>::iterator& i)
{
    i = m_doors.find(id);
    if (i == m_doors.end())
    {
        return false;
    }
    else
    {
        if (i->second.joint) // temp for fake doors
            return true;
        else
            return false;
    }
}
bool CCar::is_Door(u16 id)
{
    xr_map<u16, SDoor>::iterator i;
    i = m_doors.find(id);
    if (i == m_doors.end())
    {
        return false;
    }
    return true;
}

void CCar::ParseDefinitions()
{
    bone_map.clear();

    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    bone_map.insert(std::make_pair(pKinematics->LL_GetBoneRoot(), physicsBone()));
    CInifile* ini = pKinematics->LL_UserData();
    R_ASSERT2(ini, "Car has no description !!! See ActorEditor Object - UserData");
    CExplosive::Load(ini, "explosion");
    ///////////////////////////car definition///////////////////////////////////////////////////
    for (const ChassisDef::Wheel& wheel : chassis().def().wheels)
        m_wheels_map.emplace(wheel.bone, SWheel(this, wheel.bone));
    fill_exhaust_vector(ini->r_string("car_definition", "exhausts"), m_exhausts);
    fill_doors_map(ini->r_string("car_definition", "doors"), m_doors);

    if (ini->line_exist("car_definition", "exhaust_particles"))
        m_exhaust_particles = ini->r_string("car_definition", "exhaust_particles");
    m_lights.Load(*this);

    if (ini->section_exist("animations"))
    {
        m_driver_anim_type = ini->r_u16("animations", "driver_animation_type");
    }

    if (ini->section_exist("doors"))
    {
        m_doors_torque_factor = ini->r_u16("doors", "open_torque_factor");
    }

    m_damage_particles.Init(this);
}

void CCar::CreateSkeleton(CSE_Abstract* po)
{
    if (!Visual())
        return;
    IRenderVisual* pVis = Visual();
    IKinematics* pK = smart_cast<IKinematics*>(pVis);
    IKinematicsAnimated* pKA = smart_cast<IKinematicsAnimated*>(pVis);
    if (pKA)
    {
        pKA->PlayCycle("idle");
        pK->CalculateBones(TRUE);
    }
    phys_shell_verify_object_model(*this);

    m_pPhysicsShell = P_build_Shell(this, false, &bone_map);

    ApplySpawnIniToPhysicShell(&po->spawn_ini(), m_pPhysicsShell, false);
    ApplySpawnIniToPhysicShell(pK->LL_UserData(), m_pPhysicsShell, false);
}

void CCar::Init()
{
    CPHCollisionDamageReceiver::Init();

    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    CInifile* ini = pKinematics->LL_UserData();
    R_ASSERT2(ini, "Car has no description !!! See ActorEditor Object - UserData");

    if (ini->section_exist("air_resistance"))
    {
        PPhysicsShell()->SetAirResistance(default_k_l * ini->r_float("air_resistance", "linear_factor"),
            default_k_w * ini->r_float("air_resistance", "angular_factor"));
    }
    b_exploded = false;
    m_root_transform.set(bone_map.find(pKinematics->LL_GetBoneRoot())->second.element->mXFORM);
    m_pPhysicsShell->set_DynamicScales(1.f, 1.f);
    CDamagableItem::Init(GetfHealth(), 3);
    float l_time_to_explosion = READ_IF_EXISTS(ini, r_float, "car_definition", "time_to_explosion", 120.f);
    CDelayedActionFuse::Initialize(l_time_to_explosion, CDamagableItem::DamageLevelToHealth(2));
    for (auto& [bone, wheel] : m_wheels_map)
    {
        wheel.Init();
        wheel.CDamagableHealthItem::Init(100.f, 2);
    }

    {
        xr_vector<SExhaust>::iterator i, e;
        i = m_exhausts.begin();
        e = m_exhausts.end();
        for (; i != e; ++i)
            i->Init();
    }

    {
        xr_map<u16, SDoor>::iterator i, e;
        i = m_doors.begin();
        e = m_doors.end();
        for (; i != e; ++i)
        {
            i->second.Init();
            i->second.CDamagableHealthItem::Init(100, 1);
        }
    }

    if (ini->section_exist("damage_items"))
    {
        CInifile::Sect& data = ini->r_section("damage_items");
        for (auto I = data.Data.cbegin(); I != data.Data.cend(); ++I)
        {
            const CInifile::Item& item = *I;
            u16 index = pKinematics->LL_BoneID(item.first.c_str());
            R_ASSERT3(index != BI_NONE, "Wrong bone name", item.first.c_str());
            xr_map<u16, SWheel>::iterator i = m_wheels_map.find(index);

            if (i != m_wheels_map.end())
                i->second.CDamagableHealthItem::Init(float(atof(item.second.c_str())), 2);
            else
            {
                xr_map<u16, SDoor>::iterator i = m_doors.find(index);
                R_ASSERT3(i != m_doors.end(), "only wheel and doors bones allowed for damage defs", item.first.c_str());
                i->second.CDamagableHealthItem::Init(float(atof(item.second.c_str())), 1);
            }
        }
    }

    if (ini->section_exist("immunities"))
    {
        LoadImmunities("immunities", ini);
    }

    CDamageManager::reload("car_definition", "damage", ini);
}

void CCar::PhTune(float step)
{
    for (u16 i = PPhysicsShell()->get_ElementsNumber(); i != 0; i--)
    {
        CPhysicsElement* e = PPhysicsShell()->get_ElementByStoreOrder(i - 1);
        if (e->isActive() && e->isEnabled())
            e->applyForce(0, e->getMass() * AntiGravityAccel(), 0);
    }
}
float CCar::EffectiveGravity()
{
    float g = physics_world()->Gravity();
    if (CPHUpdateObject::IsActive())
        g *= 0.5f;
    return g;
}
float CCar::AntiGravityAccel() { return physics_world()->Gravity() - EffectiveGravity(); }
float CCar::GravityFactorImpulse() { return _sqrt(EffectiveGravity() / physics_world()->Gravity()); }
void CCar::UpdateExhausts()
{
    const bool play = chassis().runs();
    if (play != m_exhausts_play)
    {
        for (SExhaust& exhaust : m_exhausts)
            play ? exhaust.Play() : exhaust.Stop();
        m_exhausts_play = play;
    }
    if (!play)
        return;
    for (SExhaust& exhaust : m_exhausts)
        exhaust.Update();
}

void CCar::ClearExhausts()
{
    xr_vector<SExhaust>::iterator i, e;
    i = m_exhausts.begin();
    e = m_exhausts.end();
    for (; i != e; ++i)
        i->Clear();
}

bool CCar::DoorUse(u16 id)
{
    xr_map<u16, SDoor>::iterator i;
    if (is_Door(id, i))
    {
        i->second.Use();
        return true;
    }
    else
    {
        return false;
    }
}

bool CCar::DoorSwitch(u16 id)
{
    xr_map<u16, SDoor>::iterator i;
    if (is_Door(id, i))
    {
        i->second.Switch();
        return true;
    }
    else
    {
        return false;
    }
}
bool CCar::DoorClose(u16 id)
{
    xr_map<u16, SDoor>::iterator i;
    if (is_Door(id, i))
    {
        i->second.Close();
        return true;
    }
    else
    {
        return false;
    }
}

bool CCar::DoorOpen(u16 id)
{
    xr_map<u16, SDoor>::iterator i;
    if (is_Door(id, i))
    {
        i->second.Open();
        return true;
    }
    else
    {
        return false;
    }
}

void CCar::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    CExplosive::OnEvent(event);

    //обработка сообщений, нужных для работы с багажником машины
    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        IGameObject* O = Level().Objects.net_Find(event.as<GameEvent::Object>().id);
        if (!O)
            break;
        if (CInventoryItem* item = smart_cast<CInventoryItem*>(O); item && GetInventory()->CanTakeItem(item))
        {
            O->H_SetParent(this);
            GetInventory()->Take(smart_cast<CGameObject*>(O), false, false);
        }
        else
        {
            Level().Post({ GE_OWNERSHIP_REJECT, ID(), GameEvent::Release{ O->ID() } });
        }
    }
    break;
    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        IGameObject* O = Level().Objects.net_Find(id);
        if (!O)
            break;

        const bool dont_create_shell = (event.type == GE_TRADE_SELL) || just_before_destroy;
        O->SetTmpPreDestroy(just_before_destroy);
        GetInventory()->DropItem(smart_cast<CGameObject*>(O), just_before_destroy, dont_create_shell);
    }
    break;
    }
}

void CCar::ResetScriptData(void* P) { CScriptEntity::ResetScriptData(P); }
void CCar::PhDataUpdate(float step)
{
    for (int k = 0; k < (int)m_doors_update.size(); ++k)
    {
        SDoor* D = m_doors_update[k];
        if (!D->update)
        {
            m_doors_update.erase(m_doors_update.begin() + k);
            --k;
        }
        else
        {
            D->Update();
        }
    }
}

bool CCar::UsedAI_Locations() { return (FALSE); }
void CCar::OnAfterExplosion() {}
void CCar::OnBeforeExplosion() { setEnabled(FALSE); }
void CCar::CarExplode()
{
    if (b_exploded)
        return;
    CPHSkeleton::SetNotNeedSave();
    if (m_car_weapon)
        m_car_weapon->Action(CCarWeapon::eWpnActivate, 0);
    m_lights.TurnOffHeadLights();
    b_exploded = true;
    CExplosive::GenExplodeEvent(Position(), Fvector().set(0.f, 1.f, 0.f));

    seats().clear();

    if (CPHDestroyable::CanDestroy())
        CPHDestroyable::Destroy(ID(), "physic_destroyable_object");
}

IC void CCar::fill_exhaust_vector(LPCSTR S, xr_vector<SExhaust>& exhausts)
{
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    string64 S1;
    int count = _GetItemCount(S);
    for (int i = 0; i < count; ++i)
    {
        _GetItem(S, i, S1);

        u16 bone_id = pKinematics->LL_BoneID(S1);

        exhausts.push_back(SExhaust(this));
        SExhaust& exhaust = exhausts.back();
        exhaust.bone_id = bone_id;

        auto J = bone_map.find(bone_id);
        if (J == bone_map.end())
            bone_map.insert(std::make_pair(bone_id, physicsBone()));
    }
}

IC void CCar::fill_doors_map(LPCSTR S, xr_map<u16, SDoor>& doors)
{
    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());
    string64 S1;
    int count = _GetItemCount(S);
    for (int i = 0; i < count; ++i)
    {
        _GetItem(S, i, S1);

        u16 bone_id = pKinematics->LL_BoneID(S1);
        SDoor door(this);
        door.bone_id = bone_id;
        doors.insert(std::make_pair(bone_id, door));
        auto J = bone_map.find(bone_id);
        if (J == bone_map.end())
            bone_map.insert(std::make_pair(bone_id, physicsBone()));
    }
}

IFactoryObject* CCar::_construct()
{
    inherited::_construct();
    CScriptEntity::_construct();
    return (this);
}

u16 CCar::Initiator()
{
    const CEntityAlive* const driver = occupant(SeatRole::Driver);
    return g_Alive() && driver ? driver->ID() : ID();
}

bool CCar::CanRemoveObject() { return CExplosive::IsExploded() && !CExplosive::IsSoundPlaying(); }
void CCar::SetExplodeTime(u32 et)
{
    CDelayedActionFuse::Initialize(float(et) / 1000.f, CDamagableItem::DamageLevelToHealth(2));
}
u32 CCar::ExplodeTime()
{
    if (CDelayedActionFuse::isInitialized())
        return u32(CDelayedActionFuse::Time() * 1000.f);
    else
        return 0;
}

void CCar::Die(IGameObject* who)
{
    inherited::Die(who);
    CarExplode();
}

/***** added by Ray Twitty (aka Shadows) START *****/
// получить и задать текущее количество топлива
float CCar::GetfFuel()
{
    const DriveTrain* const train = chassis().train();
    return train ? train->fuel() : 0.f;
}

void CCar::SetfFuel(float fuel)
{
    if (DriveTrain* const train = chassis().train())
        train->set_fuel(fuel);
}

// получить и задать размер топливного бака
float CCar::GetfFuelTank()
{
    const DriveTrain* const train = chassis().train();
    return train ? train->def().tank : 0.f;
}

void CCar::SetfFuelTank(float fuel_tank)
{
    if (DriveTrain* const train = chassis().train())
        train->def().tank = fuel_tank;
}

// получить и задать величину потребление топлива
float CCar::GetfFuelConsumption()
{
    const DriveTrain* const train = chassis().train();
    return train ? train->def().burns : 0.f;
}

void CCar::SetfFuelConsumption(float fuel_consumption)
{
    if (DriveTrain* const train = chassis().train())
        train->def().burns = fuel_consumption;
}

// прибавить или убавить количество топлива
void CCar::ChangefFuel(float fuel)
{
    if (DriveTrain* const train = chassis().train())
        train->add_fuel(fuel);
}

// прибавить или убавить жизней :)
void CCar::ChangefHealth(float health)
{
    float current_health = GetfHealth();
    if(current_health + health < 0)
    {
        SetfHealth(0);
        return;
    }

    if(health < 1 - current_health)
        SetfHealth(current_health + health);
	else
        SetfHealth(1);
}

// активен ли сейчас двигатель
bool CCar::isActiveEngine()
{
    return chassis().runs();
}

float CCar::GetRPM()
{
    const DriveTrain* const train = chassis().train();
    return train ? train->turns() : 0.f;
}

void CCar::SetRPM(float val)
{
    if (DriveTrain* const train = chassis().train())
        train->set_turns(val);
}
/***** added by Ray Twitty (aka Shadows) END *****/
