#pragma once

#include "xrEngine/PS_instance.h"

class IParticleCustom;

extern const Fvector zero_vel;

class CParticlesObject : public CPS_Instance
{
    using inherited = CPS_Instance;

    IParticleCustom* m_effect{}; // the visual, null when its name is unknown

    // Where the effect's source stands (play_at_pos, SetXFORM, UpdateParent).
    Fmatrix m_frame;
    Fvector m_velocity{};
    bool m_placed{};

    // What the game asked of the effect since the particles' last stage, which does it: outside the stage the effect is
    // only read, so the picture is built from it while the game goes on.
    struct
    {
        bool move{}, local{}; // take the place above; `local`: the particles live in its space
        bool clear{}, play{}, stop{}, hud{};
    } m_orders;

    bool m_bLooped; //флаг, что система зациклена
    bool m_bStopping; //вызвана функция Stop()

    void Init(LPCSTR p_name, IRender_Sector::sector_id_t sector_id, BOOL bAutoRemove);
    void Move(const Fmatrix& m, const Fvector& vel, bool local);
    void UpdateSpatial();

protected:
    void Simulate(u32 dt) override;
    void Settle(u32 dt) override;

public:
    CParticlesObject(LPCSTR p_name, BOOL bAutoRemove, bool destroy_on_game_load);

    void renderable_Render(u32 context_id, IRenderable* root) override;

    Fvector& Position() const;
    Fvector spatial_sector_point() override;
    void SetXFORM(const Fmatrix& m);
    const Fmatrix& XFORM() const { return m_frame; }
    void UpdateParent(const Fmatrix& m, const Fvector& vel);

    void play_at_pos(const Fvector& pos, BOOL xform = FALSE);
    virtual void Play(bool bHudMode);
    void Stop(BOOL bDefferedStop = TRUE);
    bool IsLooped() { return m_bLooped; }
    bool IsAutoRemove();
    bool IsPlaying();
    void SetAutoRemove(bool auto_remove);

    const shared_str Name();

public:
    static CParticlesObject* Create(LPCSTR p_name, BOOL bAutoRemove = TRUE, bool remove_on_game_load = true)
    {
        return xr_new<CParticlesObject>(p_name, bAutoRemove, remove_on_game_load);
    }
    static void Destroy(CParticlesObject*& p)
    {
        if (p)
        {
            p->PSI_destroy();
            p = 0;
        }
    }
};
