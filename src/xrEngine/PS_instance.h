#pragma once
#ifndef _CPS_Instance_H_
#define _CPS_Instance_H_

#include "xrCDB/ISpatial.h"
#include "IRenderable.h"
#include "xrCore/_bitwise.h"

// A particle system of the game. All of them live through a frame together, in the particles' stage of the frame
// (IGame_Persistent::UpdateParticles); nothing else moves them.
class CPS_Instance : public SpatialBase, public RenderableBase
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

    // One frame of it, `dt` milliseconds long. Any thread may simulate it and has it for itself meanwhile, not what it
    // shares with others. The game's thread then settles what came of that.
    virtual void Simulate(u32 dt) = 0;
    virtual void Settle(u32 dt);

public:
    CPS_Instance(bool destroy_on_game_load);
    ~CPS_Instance() override;

    IC const bool& destroy_on_game_load() const { return m_destroy_on_game_load; }
    virtual void PSI_destroy();
    IC bool PSI_alive() { return m_iLifeTime > 0; }
    IC bool PSI_IsAutomatic() { return m_bAutoRemove; }
    IC void PSI_SetLifeTime(float life_time) { m_iLifeTime = iFloor(life_time * 1000); }
    virtual void Play(bool bHudMode) = 0;
    IRenderable* dcast_Renderable() override { return this; }
};

#endif
