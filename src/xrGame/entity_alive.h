#pragma once

#include "Entity.h"
#include "seats/SeatOccupant.h"

using STR_VECTOR = xr_vector<shared_str>;

class CEntityCondition;
class CCharacterPhysicsSupport;
class CMaterialManager;
class CVisualMemoryManager;

class CEntityAlive : public CEntity
{
protected:
    using inherited = CEntity;

private:
    u32 m_used_time;

public:
    virtual CEntityAlive* cast_entity_alive() { return this; }

    bool m_bMobility;
    float m_fAccuracy;
    float m_fIntelligence;
    u32 m_use_timeout;

private:
    bool m_is_agresive;
    bool m_is_start_attack;
    // m_PhysicMovementControl
    // CPHMovementControl		*m_PhysicMovementControl;
    SeatOccupant m_sitting{*this};

public:
    // The seat of an object he is in. What follows it is told by it alone.
    [[nodiscard]] SeatOccupant& sitting() { return m_sitting; }
    [[nodiscard]] const SeatOccupant& sitting() const { return m_sitting; }
    // Who sits gets of it what his seat lets through.
    void TakeHit(SHit& hit) override;
    [[nodiscard]] virtual bool can_sit() const;
    virtual void sat_down(Seat& seat);
    virtual void got_up(Seat& seat, const Fvector& feet, const Fvector& velocity);
    // He is in his seat no more: he gets up, goes over to another one, or one of the two leaves the level.
    virtual void seat_vacated() {}
    virtual void seat_view_changed(Seat& /*seat*/) {}
    virtual void seat_pose_changed(Seat& /*seat*/) {}

    // General
    CEntityAlive();
    virtual ~CEntityAlive();

    // Core events
    virtual IFactoryObject* _construct();
    virtual void Load(LPCSTR section);
    virtual void reinit();
    virtual void reload(LPCSTR section);

    // object serialization
    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);

    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();
    virtual bool net_SaveRelevant();

    virtual void shedule_Update(u32 dt);
    float shedule_Scale() const override;
    virtual void create_anim_mov_ctrl(const BlendRef& b, Fmatrix* start_pose, bool local_animation);
    virtual void destroy_anim_mov_ctrl();

    virtual void HitImpulse(float amount, Fvector& vWorldDir, Fvector& vLocalDir);
    virtual void Hit(SHit* pHDS);
    virtual void Die(IGameObject* who);
    virtual void g_WeaponBones(int& L, int& R1, int& R2) = 0;
    void set_lock_corpse(bool b_l_corpse);
    bool is_locked_corpse();

    virtual float g_Radiation() const;
    virtual float SetfRadiation(float value);

    virtual float CalcCondition(float hit);

    // Visibility related
    virtual float ffGetFov() const = 0;
    virtual float ffGetRange() const = 0;

    virtual bool human_being() const { return false; }
public:
    // IC	CPHMovementControl*					PMovement					()						{return
    // m_PhysicMovementControl;}

    virtual u16 PHGetSyncItemsNumber();
    virtual CPHSynchronize* PHGetSyncItem(u16 item);

    virtual void PHGetLinearVell(Fvector& velocity);
    virtual CPHSoundPlayer* ph_sound_player();
    virtual CIKLimbsController* character_ik_controller();
    virtual ICollisionHitCallback* get_collision_hit_callback();
    virtual void set_collision_hit_callback(ICollisionHitCallback* cc);

protected:
    // The bones whose wounds burn and drip.
    xr_vector<u16> m_burning;

    virtual void StartFireParticles(CWound& wound);
    virtual void UpdateFireParticles();
    virtual void LoadFireParticles(LPCSTR section);

public:
    static void UnloadFireParticles();

protected:
    static STR_VECTOR* m_pFireParticlesVector;
    static u32 m_dwMinBurnTime;
    static float m_fStartBurnWoundSize;
    static float m_fStopBurnWoundSize;

    virtual void BloodyWallmarks(float P, const Fvector& dir, s16 element, const Fvector& position_in_object_space);
    static void LoadBloodyWallmarks(LPCSTR section);

public:
    static void UnloadBloodyWallmarks();

    void ClearBloodWounds() { m_BloodWounds.clear(); };
protected:
    virtual void PlaceBloodWallmark(const Fvector& dir, const Fvector& start_pos, float trace_dist, float wallmark_size,
        IWallMarkArray* pwallmarks_vector);

    //информация о кровавых отметках на стенах, общая для всех CEntityAlive
    static FactoryPtr<IWallMarkArray>* m_pBloodMarksVector;
    static float m_fBloodMarkSizeMax;
    static float m_fBloodMarkSizeMin;
    static float m_fBloodMarkDistance;
    static float m_fNominalHit;

    //текстурки капель крови
    static FactoryPtr<IWallMarkArray>* m_pBloodDropsVector;
    //список ран с которых капает кровь

    xr_vector<u16> m_dripping;
    //размер раны, чтоб начала капать кровь
    static float m_fStartBloodWoundSize;
    //размер раны, чтоб остановить кровь
    static float m_fStopBloodWoundSize;
    static float m_fBloodDropSize;

    //обновление ран, и рисование отметок от капающей крови
    virtual void StartBloodDrops(CWound& wound);
    virtual void UpdateBloodDrops();

    //отношения между существами и персонажами в зоне
public:
    virtual ALife::ERelationType tfGetRelationType(const CEntityAlive* tpEntityAlive) const;
    virtual bool is_relation_enemy(const CEntityAlive* tpEntityAlive) const;

    int m_monster_community{-1}; // the place of the species among the monsters

private:
    CEntityCondition* m_entity_condition;
    CMaterialManager* m_material_manager;
    bool b_eating;

protected:
    virtual CEntityConditionSimple* create_entity_condition(CEntityConditionSimple* ec);

public:
    IC CEntityCondition& conditions() const;
    IC CMaterialManager& material() const
    {
        VERIFY(m_material_manager);
        return (*m_material_manager);
    }

protected:
    [[nodiscard]] Interaction own_interaction(CActor& player) override;

    u32 m_ef_creature_type;
    u32 m_ef_weapon_type;
    u32 m_ef_detector_type;

public:
    virtual u32 ef_creature_type() const;
    virtual u32 ef_weapon_type() const;
    virtual u32 ef_detector_type() const;

    virtual CVisualMemoryManager* visual_memory() const { return (0); }

    virtual Fvector predict_position(const float& time_to_check) const;
    virtual Fvector target_position() const;
    IC bool const& is_agresive() const;
    IC void is_agresive(bool const& value);
    IC bool const& is_start_attack() const;
    IC void is_start_attack(bool const& value);
};

[[nodiscard]] inline Fvector middle_of(const CEntityAlive& body)
{
    Fvector middle;
    body.Center(middle);
    return middle;
}

#include "entity_alive_inline.h"
