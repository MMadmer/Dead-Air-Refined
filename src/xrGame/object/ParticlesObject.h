#pragma once

#include "xrEngine/PS_instance.h"
#include "xrEffects/Play/Handle.h"

#include <memory>

namespace effects
{
struct Body;
}

extern const Fvector zero_vel;

class CParticlesObject : public CPS_Instance
{
    using inherited = CPS_Instance;

    const shared_str m_name;
    effects::Handle m_effect; // none before it plays and after it is over
    std::shared_ptr<const effects::Body> m_body;

    // Where the effect's source stands (play_at_pos, SetXFORM, UpdateParent).
    Fmatrix m_frame;
    Fvector m_velocity{};

    // What the game asked of the effect since the last stage of the effects, which does it. While the effect is still being
    // made (effects::Bank) they wait.
    struct
    {
        bool move{}, local{}; // take the place above; `local`: the particles live in its space
        bool clear{}, play{}, stop{}, hud{};
    } m_orders;

    bool m_local{};   // which of the two plays
    bool m_begun{};   // it has played, so when it does not it is over
    bool m_judged{};  // m_bLooped is known
    bool m_asks_body{};
    bool m_bLooped{}; //флаг, что система зациклена
    bool m_bStopping{}; //вызвана функция Stop()

    void Move(const Fmatrix& m, const Fvector& vel, bool local);
    void Judge(bool endless);
    bool Begin();

protected:
    void Obey(u32 dt) override;
    void Settle(u32 dt) override;

public:
    CParticlesObject(LPCSTR p_name, BOOL bAutoRemove, bool destroy_on_game_load);
    ~CParticlesObject() override;

    void SetXFORM(const Fmatrix& m);
    const Fmatrix& XFORM() const { return m_frame; }
    void UpdateParent(const Fmatrix& m, const Fvector& vel);

    void play_at_pos(const Fvector& pos, BOOL xform = FALSE);
    virtual void Play(bool bHudMode) override;
    // What it is on from its next beginning on.
    void SetBody(std::shared_ptr<const effects::Body> body) { m_body = std::move(body); }
    // Whether its particles hold to that.
    bool AsksBody() const { return m_asks_body; }
    void Stop(BOOL bDefferedStop = TRUE);
    bool IsLooped();
    bool IsAutoRemove();
    bool IsPlaying();
    void SetAutoRemove(bool auto_remove);

    const shared_str& Name() const { return m_name; }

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
