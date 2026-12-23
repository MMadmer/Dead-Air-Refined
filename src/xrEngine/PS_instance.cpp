//----------------------------------------------------
// file: TempObject.cpp
//----------------------------------------------------
#include "stdafx.h"
#pragma hdrstop
#include "PS_instance.h"
#include "IGame_Persistent.h"

CPS_Instance::CPS_Instance(bool destroy_on_game_load)
    : SpatialBase(g_pGamePersistent->SpatialSpace), m_destroy_on_game_load(destroy_on_game_load)
{
    {
        // ctors run from task workers too (Lua-driven spawns) while the main thread walks the set.
        ScopeLock scope{ &g_pGamePersistent->ps_lock };
        m_place = u32(g_pGamePersistent->ps_active.size());
        g_pGamePersistent->ps_active.push_back(this);
    }
    renderable.pROS_Allowed = false;

    m_iLifeTime = int_max;
    m_bAutoRemove = true;
    m_bDead = false;
    m_lived = Device.dwTimeGlobal;
}
//----------------------------------------------------
CPS_Instance::~CPS_Instance()
{
    {
        ScopeLock scope{ &g_pGamePersistent->ps_lock };
        auto& active = g_pGamePersistent->ps_active;
        VERIFY(active[m_place] == this);
        active[m_place] = active.back();
        active[m_place]->m_place = m_place;
        active.pop_back();

        // deleted past the destroy queue - unlink the record, no dangling pointer remains
        auto& queue = g_pGamePersistent->ps_destroy;
        const auto stale = std::remove(queue.begin(), queue.end(), this);
        if (stale != queue.end())
            queue.erase(stale, queue.end());

        // same story for the play queue: a finalizer-deleted instance must not stay scheduled
        auto& play = g_pGamePersistent->ps_needtoplay;
        const auto stale_play = std::remove(play.begin(), play.end(), this);
        if (stale_play != play.end())
            play.erase(stale_play, play.end());
    }

    spatial_unregister();
}
//----------------------------------------------------
void CPS_Instance::Settle(u32 dt)
{
    m_iLifeTime -= int(dt);

    // remove???
    if (m_bDead)
        return;
    if (m_bAutoRemove && m_iLifeTime <= 0)
        PSI_destroy();
}
//----------------------------------------------------
void CPS_Instance::PSI_destroy()
{
    if (m_bDead) // three independent callers; a second call double-queued the delete
        return;

    m_bDead = true;
    m_iLifeTime = 0;
    ScopeLock scope{ &g_pGamePersistent->ps_lock };
    g_pGamePersistent->ps_destroy.push_back(this);
}
//----------------------------------------------------
void CPS_Instance::PSI_internal_delete()
{
    CPS_Instance* self = this;
    xr_delete(self);
}
