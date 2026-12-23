// Engine.cpp: implementation of the CEngine class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "Engine.h"

#include "Frame/FrameSystems.h"
#include "xr_input.h"

CEngine Engine;

CEngine::CEngine() {}
CEngine::~CEngine() {}

extern void msCreate(pcstr name);

void CEngine::Initialize()
{
#ifdef DEBUG
    msCreate("game");
#endif

    eQuit = Event.Handler_Attach("KERNEL:quit", this);

    // the game's systems come first in every phase
    const std::array tables{xrGame::FrameTable(), xray::frame::engine_table()};
    const xr_string refusal = Frame.build(tables);
    R_ASSERT3(refusal.empty(), "The systems of the frame do not fit together", refusal.c_str());
}

void CEngine::Destroy()
{
    Sheduler.Destroy();
    XRC.r_clear_compact();

    Event.Handler_Detach(eQuit, this);
    Event._destroy();
}

void CEngine::OnEvent(EVENT E, u64 P1, u64 P2)
{
    if (E == eQuit)
    {
        if (pInput != nullptr)
            pInput->GrabInput(false);

        SDL_Event quit = { SDL_EVENT_QUIT };
        SDL_PushEvent(&quit);
    }
}
