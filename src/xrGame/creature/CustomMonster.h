// CustomMonster.h: interface for the CCustomMonster class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "object/entity_alive.h"
#include "object/creature_drive.h"
#include "creature/creature_pose.h"
#include "object/script_entity.h"
#include "object/ai/perception/eye.h"
#include "object/seats/SeatGunner.h"
#include "xrEngine/Feel_Sound.h"
#include "xrEngine/Feel_Touch.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCommon/xr_flat_map.h"
#include "object/GameObject.h"
#include "object/seats/SeatOccupant.h"

class CEntity;
class CPHSynchronize;
class CParticlesPlayer;
class CPhysicsShellHolder;
class CSE_Abstract;
class CSound_UserDataVisitor;
class CVisualMemoryManager;
class Seat;
struct SHit;

namespace Perception
{
struct Belief;
struct Estimate;
} // namespace Perception

namespace MonsterSpace
{
struct SBoneRotation;
};

class CMotionDef;
class IKinematicsAnimated;
class CMemoryManager;
class CItemManager;
class CEnemyManager;
class CDangerManager;
class CMovementManager;
class CSoundPlayer;
class CAI_Stalker;
class CDangerObject;
class SeatDriver;
class moving_object;

class CCustomMonster : public CEntityAlive,
                       public CScriptEntity,
                       public Perception::Watcher,
                       public Feel::Sound,
                       public Feel::Touch
{
protected:
    using inherited = CEntityAlive;

private:
    CMemoryManager* m_memory_manager;
    CMovementManager* m_movement_manager;
    CSoundPlayer* m_sound_player;

private:
    u32 m_client_update_delta;
    u32 m_last_client_update_time;

protected:
    struct SAnimState
    {
        MotionID fwd;
        MotionID back;
        MotionID ls;
        MotionID rs;

        void Create(IKinematicsAnimated* K, LPCSTR base);
    };

private:
    xr_vector<CLASS_ID> m_killer_clsids;

public:
    // Eyes
    Fmatrix eye_matrix;
    int eye_bone;
    float eye_fov;
    float eye_range;

private:
    Perception::Eye m_eye;

public:
    Perception::Eye& eye() { return m_eye; }
    const Perception::Eye& eye() const { return m_eye; }

    float m_fCurSpeed;

    Fvector m_tEyeShift;

    Fvector tWatchDirection;

    virtual void Think() = 0;

    float m_fTimeUpdateDelta;
    u32 m_dwLastUpdateTime;

    u32 m_dwCurrentTime; // time updated in UpdateCL

    CCreaturePose m_pose;
    // The fields every creature's record begins with, as the server's copy reads them.
    void export_state(NET_Packet& P) const;
    // The game graph's vertex the creature is at, twice, with the distance to it.
    void export_game_vertex(NET_Packet& P) const;
    //------------------------------

    virtual bool feel_touch_on_contact(IGameObject*) override;
    virtual bool feel_touch_contact(IGameObject*) override;
    // utils
    void mk_rotation(Fvector& dir, SRotation& R);

    // stream executors
    virtual void Exec_Action(float dt);
    virtual void Exec_Look(float dt);
    void ask_sight();

    // Perception::Watcher
    bool eye_open() const override;
    Fvector eye_place() override;
    Fmatrix eye_view() override;
    Rays eye_rays() override;

    virtual void UpdateCamera();

private:
    xr_vector<xr_unique_ptr<CreatureDrive>> m_drives;
    CreatureDrive* m_drive{};

protected:
    // The ways its body moves, known once it is loaded; it begins with the first one.
    virtual std::span<const CreatureDrives::Kind* const> drive_kinds() const;

public:
    // The one its body moves by now.
    [[nodiscard]] CreatureDrive& drive() const { return *m_drive; }
    [[nodiscard]] Fvector up() const override;

    template <class Drive>
    [[nodiscard]] Drive* drive_of() const
    {
        for (const xr_unique_ptr<CreatureDrive>& own : m_drives)
        {
            if (Drive* const found = dynamic_cast<Drive*>(own.get()))
                return found;
        }
        return nullptr;
    }

    void move_by(CreatureDrive& drive);

public:
    CCustomMonster();
    virtual ~CCustomMonster();

public:
    virtual CEntityAlive* cast_entity_alive() override { return this; }
    virtual CEntity* cast_entity() override { return this; }
public:
    virtual IFactoryObject* _construct() override;
    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void Die(IGameObject* who) override;

    virtual void HitSignal(float P, Fvector& vLocalDir, IGameObject* who);
    virtual void g_WeaponBones(int& /**L**/, int& /**R1**/, int& /**R2**/) override{};
    virtual void shedule_Update(u32 DT) override;
    float shedule_Scale() const override;
    // The time a look of this turn is worth, seconds.
    [[nodiscard]] float sight_time(float turn) const;
    virtual void UpdateCL() override;

    // Network
    virtual void net_Export(NET_Packet& P) override; // export to server

    virtual void SelectAnimation(const Fvector& _view, const Fvector& _move, float speed) = 0;

    virtual bool is_base_monster_with_enemy() const { return false; }
// debug

    virtual bool bfExecMovement() { return (false); };
    IC bool angle_lerp_bounds(float& a, float b, float c, float d);
    IC void vfNormalizeSafe(Fvector& Vector);

public:
    virtual float ffGetFov() const override { return eye_fov; }
    virtual float ffGetRange() const override { return eye_range; }
    void set_fov(float new_fov);
    void set_range(float new_range);
    virtual Feel::Sound* dcast_FeelSound() override { return this; }
    virtual void Hit(SHit* pHDS) override;

    virtual void net_Destroy() override;
    virtual bool UsedAI_Locations() override;
    // Who does not go by the ground stays where it is.
    bool can_validate_position_on_spawn() override { return !drive().finds_own_way(); }
    ///////////////////////////////////////////////////////////////////////
    virtual u16 PHGetSyncItemsNumber() override { return inherited::PHGetSyncItemsNumber(); }
    virtual CPHSynchronize* PHGetSyncItem(u16 item) override { return inherited::PHGetSyncItem(item); }
    ///////////////////////////////////////////////////////////////////////
public:
    virtual void Load(LPCSTR section) override;
    virtual void reinit() override;
    virtual void reload(LPCSTR section) override;
    virtual const SRotation Orientation() const override;
    virtual float get_custom_pitch_speed(float def_speed) { return def_speed; }
    virtual bool human_being() const override { return (false); }

    virtual void save(NET_Packet& output_packet) override;
    virtual void load(IReader& input_packet) override;
    virtual bool net_SaveRelevant() override { return inherited::net_SaveRelevant(); }
    virtual const MonsterSpace::SBoneRotation& head_orientation() const;

    // Moves the creature for the frame: where it stands after it is given back. Chooses its animation.
    virtual void UpdatePositionAnimation(Fvector& position);
    // Something else moves and turns the body: an animation, or the object it sits on.
    [[nodiscard]] bool body_carried() const { return animation_movement_controlled() || sitting() || held(); }
    // Somebody has him in his hands, and nothing of his own moves him.
    [[nodiscard]] virtual bool held() const { return false; }
    bool ObjectIsLed() const override { return inherited::ObjectIsLed() || held(); }

    [[nodiscard]] bool can_sit() const override;
    void sat_down(Seat& seat) override;
    void got_up(Seat& seat, const Fvector& feet, const Fvector& velocity) override;
    void seat_vacated() override;
    // Who drives for it when a script tells it where to; without a word he does nothing.
    [[nodiscard]] SeatDriver& seat_driver();
    void OnChangeVisual() override;
    virtual CPhysicsShellHolder* cast_physics_shell_holder() override { return this; }
    virtual CParticlesPlayer* cast_particles_player() override { return this; }
    virtual CCustomMonster* cast_custom_monster() override { return this; }
    virtual CScriptEntity* cast_script_entity() override { return this; }
    void load_killer_clsids(LPCSTR section);
    bool is_special_killer(IGameObject* obj);

    IC CMemoryManager& memory() const;
    void feel_sound_new(IGameObject* who, int type, const CSound_UserDataPtr& user_data,
        const Fvector& position, float power) override;

    // What it takes to be so of another creature: null when it knows nothing of it.
    virtual const Perception::Belief* belief(u16 id) const { return nullptr; }
    // A word of where another creature is.
    virtual void learn(const CEntityAlive& creature, const Perception::Estimate& word) {}

    virtual bool useful(const CItemManager* manager, const CGameObject* object) const;
    virtual float evaluate(const CItemManager* manager, const CGameObject* object) const;
    virtual bool useful(const CEnemyManager* manager, const CEntityAlive* object) const;
    virtual float evaluate(const CEnemyManager* manager, const CEntityAlive* object) const;
    virtual bool useful(const CDangerManager* manager, const CDangerObject& object) const;
    virtual float evaluate(const CDangerManager* manager, const CDangerObject& object) const;

protected:
    float m_panic_threshold;

public:
    IC float panic_threshold() const;

private:
    CSound_UserDataVisitor* m_sound_user_data_visitor;

protected:
    virtual CSound_UserDataVisitor* create_sound_visitor();
    virtual CMemoryManager* create_memory_manager();
    virtual CMovementManager* create_movement_manager();

public:
    IC CMovementManager& movement() const;
    IC CSoundPlayer& sound() const;
    IC CSound_UserDataVisitor* sound_user_data_visitor() const;

protected:
    float m_far_plane_factor;
    float m_fog_density_factor;

public:
    virtual void update_range_fov(float& new_range, float& new_fov, float start_range, float start_fov);

public:
    void update_sound_player();
    virtual void on_restrictions_change();

    virtual LPCSTR visual_name(CSE_Abstract* server_entity) override;

public:
    virtual void on_enemy_change(const CEntityAlive* enemy);
    virtual CVisualMemoryManager* visual_memory() const override;

public:
    IC float client_update_fdelta() const;
    IC const u32& client_update_delta() const;
    IC const u32& last_client_update_time() const;

    //////////////////////////////////////////////////////////////////////////
    // Critical Wounds
    //////////////////////////////////////////////////////////////////////////
public:
    using CriticalWoundType = u32;

private:
    using BODY_PART = xr_flat_map<u16, CriticalWoundType>;

protected:
    u32 m_last_hit_time;
    float m_critical_wound_threshold;
    float m_critical_wound_decrease_quant;
    float m_critical_wound_accumulator;
    CriticalWoundType m_critical_wound_type;
    BODY_PART m_bones_body_parts;

protected:
    virtual void load_critical_wound_bones() {}
    virtual bool critical_wound_external_conditions_suitable() { return true; }
    virtual void critical_wounded_state_start() {}
    bool update_critical_wounded(const u16& bone_id, const float& power);

public:
    IC void critical_wounded_state_stop();

public:
    IC bool critically_wounded();
    IC const u32& critical_wound_type() const;

    //////////////////////////////////////////////////////////////////////////
private:
    bool m_invulnerable;

public:
    IC void invulnerable(const bool& invulnerable);
    IC bool invulnerable() const;

private:
    moving_object* m_moving_object;

public:
    IC moving_object* get_moving_object() const;
    virtual void spatial_move() override;
    virtual Fvector predict_position(const float& time_to_check) const override;
    virtual Fvector target_position() const override;

private:
    xr_unique_ptr<SeatDriver> m_seat_driver;
    SeatGunner m_seat_gunner;
    u16 m_seat_enemy{u16(-1)}; // the weapon of the seat is turned to
    bool m_seat_may_fire{};

    void turn_with_body();
    const CEntityAlive* enemy_for_seat(const Seat& seat) const;
    bool seat_target(SeatTarget& target) const;
    [[nodiscard]] bool has_free_line(const SeatGun& gun, const Seat& seat, const CEntityAlive& enemy) const;

protected:
    // Its turn and its frame in a seat, in place of what it thinks and walks by on its feet.
    virtual void think_in_seat();
    virtual void ride();

protected:
    bool m_update_rotation_on_frame;

public:
    virtual void create_anim_mov_ctrl(const BlendRef& b, Fmatrix* start_pose, bool local_animation) override;
    virtual void destroy_anim_mov_ctrl() override;
    virtual void ForceTransform(Fmatrix const& m) override;

public:
    virtual Fvector spatial_sector_point() override;
};

#include "creature/CustomMonster_inline.h"
