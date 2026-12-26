#pragma once
#ifndef _CPS_Instance_H_
#define _CPS_Instance_H_

// An effect that an object of the game plays. All of them live through a frame together, in the effects' stage of the
// frame (IGame_Persistent::UpdateParticles); nothing else moves them.
class CPS_Instance : private Noncopyable
{
    friend class IGame_Persistent;

private:
    bool m_destroy_on_game_load;
    u32 m_place; // in ps_active
    u32 m_lived; // the time its last frame ended

protected:
    int m_iLifeTime;
    bool m_bAutoRemove;
    bool m_bDead;

protected:
    virtual void PSI_internal_delete();

    // One frame of it, `dt` milliseconds long, on the game's thread: what the game asked of the effect is done before all
    // effects live through the frame, and what came of it is seen after that.
    virtual void Obey(u32 dt) = 0;
    virtual void Settle(u32 dt);

public:
    CPS_Instance(bool destroy_on_game_load);
    virtual ~CPS_Instance();

    IC const bool& destroy_on_game_load() const { return m_destroy_on_game_load; }
    virtual void PSI_destroy();
    IC bool PSI_alive() { return m_iLifeTime > 0; }
    IC bool PSI_IsAutomatic() { return m_bAutoRemove; }
    IC void PSI_SetLifeTime(float life_time) { m_iLifeTime = iFloor(life_time * 1000); }
    virtual void Play(bool bHudMode) = 0;
};

#endif
