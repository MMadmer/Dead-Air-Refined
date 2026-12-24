//-----------------------------------------------------------------------------
// File: x_ray.cpp
//
// Programmers:
// Oles - Oles Shishkovtsov
// AlexMX - Alexander Maksimchuk
//-----------------------------------------------------------------------------
#include "stdafx.h"

#include "x_ray.h"

#include "Start/EngineServices.h"
#include "grizzly_splash.h"

constexpr size_t MAX_WINDOW_EVENTS = 32;

CApplication::CApplication(pcstr commandLine)
{
    Threading::SetCurrentThreadName("Primary thread");
    const xr_string refusal = m_services.build(xray::start::engine_services(commandLine));
    R_ASSERT3(refusal.empty(), "The services of the engine cannot be started", refusal.c_str());
    m_services.start();
}

int CApplication::Run()
{
    grizzly_splash_hide();
    Device.Run();

    for (SDL_PumpEvents(); !SDL_HasEvent(SDL_EVENT_QUIT); SDL_PumpEvents())
    {
        bool canCallActivate = false;
        bool shouldActivate = false;

        SDL_Event events[MAX_WINDOW_EVENTS];
        const int count = SDL_PeepEvents(events, MAX_WINDOW_EVENTS,
            SDL_GETEVENT, SDL_EVENT_DISPLAY_FIRST, SDL_EVENT_WINDOW_LAST);

        for (int i = 0; i < count; ++i)
        {
            const SDL_Event event = events[i];

            switch (event.type)
            {
            case SDL_EVENT_WINDOW_SHOWN:
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
            case SDL_EVENT_WINDOW_RESTORED:
            case SDL_EVENT_WINDOW_MAXIMIZED:
            case SDL_EVENT_WINDOW_HIDDEN:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
            case SDL_EVENT_WINDOW_MINIMIZED:
            {
                const auto window = SDL_GetWindowFromID(event.window.windowID);
                const bool activate = event.type != SDL_EVENT_WINDOW_HIDDEN &&
                    event.type != SDL_EVENT_WINDOW_FOCUS_LOST && event.type != SDL_EVENT_WINDOW_MINIMIZED;

                if (window != Device.m_sdlWnd)
                    Device.OnWindowActivate(window, activate);
                else
                {
                    canCallActivate = true;
                    shouldActivate = activate;
                }
                continue;
            }
            } // switch (event.type)

            // Only process event in Device
            // if it wasn't processed in the switch above
            Device.ProcessEvent(event);
        } // for (int i = 0; i < count; ++i)

        // Workaround for screen blinking when there's too much timeouts
        if (canCallActivate)
        {
            Device.OnWindowActivate(Device.m_sdlWnd, shouldActivate);
        }

        Device.ProcessFrame();
    } // for (;;)

    Device.Shutdown();

    return 0;
}
