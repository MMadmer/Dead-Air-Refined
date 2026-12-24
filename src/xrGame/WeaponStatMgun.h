#pragma once

#include "holder_custom.h"
#include "ShootingObject.h"
#include "PhysicsShellHolder.h"
#include "HudSound.h"
class CCartridge;
class CCameraBase;

#define DESIRED_DIR 1

class CWeaponStatMgun : public CPhysicsShellHolder, public CHolderCustom, public CShootingObject
{
private:
    using inheritedPH = CPhysicsShellHolder;
    using inheritedHolder = CHolderCustom;
    using inheritedShooting = CShootingObject;

private:
    CCameraBase* camera;
    //
    static void BoneCallbackX(CBoneInstance* B);
    static void BoneCallbackY(CBoneInstance* B);
    void SetBoneCallbacks();
    void ResetBoneCallbacks();

    HUD_SOUND_COLLECTION_LAYERED m_sounds;

    // casts
public:
    CHolderCustom* cast_holder_custom() override { return this; }
    // general
public:
    CWeaponStatMgun();
    ~CWeaponStatMgun() override;

    void Load(LPCSTR section) override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override; // export to server

    void UpdateCL() override;

    void Hit(SHit* pHDS) override;

    // shooting
private:
    u16 m_rotate_x_bone, m_rotate_y_bone, m_fire_bone, m_camera_bone;
    float m_tgt_x_rot, m_tgt_y_rot, m_cur_x_rot, m_cur_y_rot, m_bind_x_rot, m_bind_y_rot;
    Fvector m_bind_x, m_bind_y;
    Fvector m_fire_dir, m_fire_pos;

    Fmatrix m_i_bind_x_xform, m_i_bind_y_xform, m_fire_bone_xform;
    Fvector2 m_lim_x_rot, m_lim_y_rot; // in bone space
    CCartridge* m_Ammo;
    float m_barrel_speed;
    Fvector2 m_dAngle;
    Fvector m_destEnemyDir;
    bool m_allow_fire;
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
    void UpdateBarrelDir();
    const Fvector& get_CurrentFirePoint() override;
    const Fmatrix& get_ParticlesXFORM() override;

    void FireStart() override;
    void FireEnd() override;
    virtual void UpdateFire();
    virtual void OnShot();
    void AddShotEffector();
    void RemoveShotEffector();
    void SetDesiredDir(float h, float p);
    bool IsHudModeNow() override { return false; };

public:
    // HolderCustom
    bool Use(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos) override { return !Owner(); };

    void OnAxisMove(float x, float y, float scaleX, float scaleY, bool invertX, bool invertY);
    void GamepadTurn(const ControllerAxisState& stick);
    CGamepadLook m_gamepad_look;

    void OnMouseMove(int x, int y) override;

    void OnKeyboardPress(int dik) override;
    void OnKeyboardRelease(int dik) override;
    void OnKeyboardHold(int dik) override;

    void OnControllerPress(int cmd, const ControllerAxisState& state) override;
    void OnControllerHold(int cmd, const ControllerAxisState& state) override;
    void OnControllerRelease(int cmd, const ControllerAxisState& state) override;

    void OnControllerAttitudeChange(Fvector change) override;

    CInventory* GetInventory() override { return nullptr; };
    void cam_Update(float dt, float fov = 90.0f) override;

    void renderable_Render(u32 context_id, IRenderable* root) override;

    bool attach_Actor(CGameObject* actor) override;
    void detach_Actor() override;
    bool allowWeapon() const override { return false; };
    bool HUDView() const override { return true; };
    Fvector ExitPosition() override { return Fvector().set(0.0f, 0.0f, 0.0f); };
    CCameraBase* Camera() override { return camera; };
    void Action(u16 id, u32 flags) override;
    void SetParam(int id, Fvector2 val) override;
};
