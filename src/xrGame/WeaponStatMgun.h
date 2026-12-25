#pragma once

#include "MountedGun.h"
#include "PhysicsShellHolder.h"
#include "parts/object_kind.h"
#include "seats/Seat.h"
#include "BoneMount.h"
#include "xrEngine/Feel_Touch.h"

class CEntityAlive;
class CParticlesObject;
class CSE_Abstract;
struct ControlIntent;
struct SHit;
struct SeatDef;
struct SeatGun;
namespace combat { struct Line; }

#define DESIRED_DIR 1

class CWeaponStatMgun : public WithParts<CPhysicsShellHolder, Parts::Seats>, public SeatHost, public CMountedGun
{
private:
    using inheritedPH = CPhysicsShellHolder;
    using inheritedShooting = CMountedGun;

private:
    bool m_trigger{}; // held by the gunner

    // general
public:
    CWeaponStatMgun();

    void Load(LPCSTR section) override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override; // export to server

    void UpdateCL() override;

    void Hit(SHit* pHDS) override;

    // shooting
private:
    CTurretMount m_mount;
    Fvector m_destEnemyDir;
    float camRelaxSpeed;
    float camMaxAngle;

    bool m_firing_disabled{};
    bool m_overheat_enabled{};
    float m_overheat_value{};
    float m_overheat_time_quant{};
    float m_overheat_decr_quant{};
    float m_overheat_threshold{};
    shared_str m_overheat_particles;
    CParticlesObject* p_overheat{};

protected:
    void FireStart() override;
    void FireEnd() override;
    void UpdateFire();
    void UpdateHeat(float dt);
    void StopOverheatParticles();
    void Shoot(const combat::Line& line) override;
    void AddShotEffector();
    void RemoveShotEffector(CEntityAlive* gunner);
    void SetDesiredDir(float h, float p);

    // Who fires it, or null.
    [[nodiscard]] CEntityAlive* gunner() const;

public:
    void renderable_Drawn() override;

    // SeatHost
    bool is_weapon() const override { return true; }
    void describe_seat(SeatDef& seat, u16 index) const override;
    void seat_taken(Seat& seat) override;
    void seat_left(Seat& seat, CEntityAlive& who) override;
    void operate(Seat& seat, const ControlIntent& intent) override;
    void lead_view(Seat& seat, CCameraBase& view) override;
    bool gun(const Seat& seat, SeatGun& gun) const override;
    bool gun_reaches(const Seat& seat, const Fvector& point) const override;
    void Action(u16 id, u32 flags) override;
    void SetParam(int id, Fvector2 val) override;
};
