#pragma once

#include "xrCore/Tuning.h"

class CActor;
class CEffectorPP;

class CObjectAnimator;
class CEffectorController;
class CameraRig;

using GET_KOEFF_FUNC = Delegate<float()>;

void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name);
void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name, float factor);
void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name, GET_KOEFF_FUNC);
void AddEffector(CameraRig& cameras, int type, const shared_str& sect_name, CEffectorController*);
void RemoveEffector(CameraRig& cameras, int type);

class CEffectorController
{
protected:
    CEffectorCam* m_ce;
    CEffectorPP* m_pe;

public:
    CEffectorController() : m_ce(nullptr), m_pe(nullptr) {}
    virtual ~CEffectorController();

    void SetPP(CEffectorPP* p) { m_pe = p; }
    void SetCam(CEffectorCam* p) { m_ce = p; }
    virtual BOOL Valid() { return m_ce || m_pe; };
    virtual float GetFactor() = 0;
};

class CAnimatorCamEffector : public CEffectorCam
{
    bool m_bCyclic;

protected:
    using inherited = CEffectorCam;

    CObjectAnimator* m_objectAnimator;

public:
    bool m_bAbsolutePositioning;
    float m_fov;

    CAnimatorCamEffector();
    ~CAnimatorCamEffector() override;
    void Start(LPCSTR fn);
    bool ProcessCam(CameraPose& view) override;
    bool Cyclic() const { return m_bCyclic; }
    void SetCyclic(bool b) { m_bCyclic = b; }
    bool Valid() override;
    float GetAnimatorLength() { return fLifeTime; };
    bool AbsolutePositioning() override { return m_bAbsolutePositioning; }
};

class CAnimatorCamEffectorScriptCB : public CAnimatorCamEffector
{
    shared_str cb_name;

protected:
    using inherited = CAnimatorCamEffector;

public:
    CAnimatorCamEffectorScriptCB(LPCSTR _cb) { cb_name = _cb; };
    bool Valid() override;
    bool AllowProcessingIfInvalid() override { return m_bAbsolutePositioning; }
    void ProcessIfInvalid(CameraPose& view) override;
};

class CAnimatorCamLerpEffector : public CAnimatorCamEffector
{
protected:
    using inherited = CAnimatorCamEffector;
    GET_KOEFF_FUNC m_func;

public:
    void SetFactorFunc(GET_KOEFF_FUNC f) { m_func = f; }
    bool ProcessCam(CameraPose& view) override;
};

class CAnimatorCamLerpEffectorConst : public CAnimatorCamLerpEffector
{
protected:
    float m_factor;

public:
    CAnimatorCamLerpEffectorConst();
    void SetFactor(float v)
    {
        m_factor = v;
        clamp(m_factor, 0.0f, 1.0f);
    }
    float GetFactor() { return m_factor; }
};

class CCameraEffectorControlled : public CAnimatorCamLerpEffector
{
    CEffectorController* m_controller;

public:
    CCameraEffectorControlled(CEffectorController* c);
    ~CCameraEffectorControlled() override;
    bool Valid() override;
};

class SndShockEffector : public CEffectorController
{
protected:
    using inherited = CEffectorController;

public:
    float m_snd_length; // ms
    float m_cur_length; // ms
    float m_end_time;
    float m_life_time;
    CActor* m_actor;

public:
    SndShockEffector();
    ~SndShockEffector() override;
    void Start(CActor* A, float snd_length, float power);
    void Update();

    BOOL Valid() override;
    BOOL InWork();
    float GetFactor() override;

private:
    void set_share(float share); // of the deafness: 1 is the whole of it
};

//////////////////////////////////////////////////////////////////////////
struct PsyStrikeView
{
    float sway; // degrees about each axis
    float sway_speed; // radians a second

    void Read(const Tuning::Section& in)
    {
        in(sway, "sway");
        in(sway_speed, "sway_speed");
    }
};
inline const Tuning::Table<PsyStrikeView> g_psy_strike_view{"engine_psy_strike_view"};

class CControllerPsyHitCamEffector final : public CEffectorCam
{
    static float SwayAngle() { return g_psy_strike_view->sway * PI / 180.f; }

protected:
    using inherited = CEffectorCam;

private:
    float m_time_total;
    float m_time_current;
    Fvector m_dangle_target;
    Fvector m_dangle_current;
    Fvector m_position_source;
    Fvector m_direction;
    float m_distance;
    float m_base_fov;
    float m_dest_fov;

public:
    CControllerPsyHitCamEffector(ECamEffectorType type, const Fvector& src_pos, const Fvector& target_pos, float time,
        float base_fov, float dest_fov);
    bool ProcessCam(CameraPose& view) override;
};
//////////////////////////////////////////////////////////////////////////
