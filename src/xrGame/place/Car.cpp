#include "StdAfx.h"
#include "place/Car.h"
//#if 0

#ifdef DEBUG
#include "xrEngine/StatGraph.h"
#include "base/PHDebug.h"
#include "xrUICore/ui_base.h"
#endif // DEBUG

#include <cmath>
#include "item/Inventory.h"
#include "Include/xrRender/Kinematics.h"
#include "object/Level.h"
#include "xrEngine/game_object_space.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include "place/car_memory.h"
#include "xrPhysics/IPHWorld.h"
#include "object/damage_manager.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "base/Hit.h"
#include "item/inventory_item.h"
#include "object/seats/SeatDef.h"
#include "object/vehicles/ChassisDef.h"
#include "object/vehicles/DriveTrain.h"
#include "object/vehicles/VehicleText.h"
#include "level/vision_client.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"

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
#ifdef DEBUG
    InitDebug();
#endif
}

CCar::~CCar()
{
    ClearExhausts();
    xr_delete(inventory);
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

    if (CInifile* const said = of_model("destroyed"))
        CPHDestroyable::Load(said, "destroyed");

    if (const CInifile* const said = of_model("visual_memory_definition"))
    {
        m_memory = xr_new<car_memory>(this);
        m_memory->reload(said->r_string("visual_memory_definition", "section"));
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

void CCar::UpdateCL()
{
#ifdef DEBUG
    DbgUbdateCl();
#endif
    VisualUpdate();
    inherited::UpdateCL();
    CExplosive::UpdateCL();
    if (const TurretGun* const gun = turret(); gun && m_memory)
        m_memory->set_camera(gun->muzzle().c, gun->muzzle().k, gun->muzzle().j);
    if (GetScriptControl() && !occupant(SeatRole::Driver))
        ProcessScripts();
}

void CCar::VisualUpdate()
{
    m_pPhysicsShell->InterpolateGlobalTransform(&XFORM());
    UpdateExhausts();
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

CInifile* CCar::of_model(const pcstr section) const
{
    CInifile* const said = PKinematics(Visual())->LL_UserData();
    return said && said->section_exist(section) ? said : nullptr;
}

xr_vector<u16> CCar::bones_of(const pcstr key) const
{
    IKinematics& model = *PKinematics(Visual());
    const pcstr list = chassis().text().read<pcstr>(key, "");
    xr_vector<u16> bones;
    string64 name;
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
    {
        const u16 bone = model.LL_BoneID(_GetItem(list, i, name));
        if (bone == BI_NONE)
            Msg("! [%s] %s: the model has no bone '%s'", cNameSect().c_str(), key, name);
        else
            bones.push_back(bone);
    }
    return bones;
}

void CCar::ParseDefinitions()
{
    bone_map.clear();
    bone_map.emplace(PKinematics(Visual())->LL_GetBoneRoot(), physicsBone());

    for (const ChassisDef::Wheel& wheel : chassis().def().wheels)
        m_wheels_map.emplace(wheel.bone, SWheel(this, wheel.bone));
    for (const u16 bone : bones_of("exhausts"))
    {
        m_exhausts.emplace_back(this).bone_id = bone;
        bone_map.emplace(bone, physicsBone());
    }
    for (const u16 bone : bones_of("doors"))
    {
        SDoor door(this);
        door.bone_id = bone;
        m_doors.emplace(bone, door);
        bone_map.emplace(bone, physicsBone());
    }
    m_exhaust_particles = chassis().text().read<pcstr>("exhaust_particles", m_exhaust_particles.c_str());

    const CInifile* const blast = of_model("explosion");
    m_has_blast = blast;
    if (blast)
        CExplosive::Load(blast, "explosion");
    if (const CInifile* const said = of_model("animations"))
        m_driver_anim_type = said->r_u16("animations", "driver_animation_type");
    if (const CInifile* const said = of_model("doors"))
        m_doors_torque_factor = said->r_u16("doors", "open_torque_factor");
    m_lights.Load(*this);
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
    if (const CInifile* const said = of_model("air_resistance"))
    {
        PPhysicsShell()->SetAirResistance(default_k_l * said->r_float("air_resistance", "linear_factor"),
            default_k_w * said->r_float("air_resistance", "angular_factor"));
    }
    b_exploded = false;
    m_root_transform.set(bone_map.find(pKinematics->LL_GetBoneRoot())->second.element->mXFORM);
    m_pPhysicsShell->set_DynamicScales(1.f, 1.f);
    CDamagableItem::Init(GetfHealth(), 3);
    const float l_time_to_explosion = chassis().text().read("time_to_explosion", 120.f);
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

    if (const CInifile* const said = of_model("damage_items"))
    {
        CInifile::Sect& data = said->r_section("damage_items");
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

    if (const CInifile* const said = of_model("immunities"))
        LoadImmunities("immunities", said);

    const VehicleText::Place damage = chassis().text().of("damage");
    CDamageManager::reload(damage.section.c_str(), "damage", damage.config);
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
    for (const auto& gun : part<Parts::Turrets>()->all())
        gun->obey(TurretGun::Work, false);
    m_lights.TurnOffHeadLights();
    b_exploded = true;
    if (m_has_blast)
        CExplosive::GenExplodeEvent(Position(), Fvector().set(0.f, 1.f, 0.f));

    seats().clear();

    if (CPHDestroyable::CanDestroy())
        CPHDestroyable::Destroy(ID(), "physic_destroyable_object");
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

bool CCar::CanRemoveObject() { return !m_has_blast || (CExplosive::IsExploded() && !CExplosive::IsSoundPlaying()); }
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
