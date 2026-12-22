#ifndef __X_RAY_H__
#define __X_RAY_H__

#include <array>

#include "xrEngine/Engine.h"
#include "xrEngine/discord_presence.h"

struct SDL_Window;
struct SDL_Surface;

ENGINE_API void InitializeSettingsAuth();
ENGINE_API void StartupProfileBegin();
ENGINE_API void StartupProfileCheckpoint(pcstr stage);
ENGINE_API void StartupProfileMenuRendered();
ENGINE_API void StartupProfileFinishAfterPresent();

// definition
class ENGINE_API CApplication final
{
    SDL_Window* m_window{};
    std::thread m_splash_thread;
    std::atomic_bool m_should_exit;

    DiscordPresence m_discord;

private:
    GameModule* m_game_module{};

private:
    void SplashProc();

    void ShowSplash(bool topmost);
    void HideSplash();

public:
    // Other
    CApplication(pcstr commandLine, GameModule* game);
    ~CApplication();

    int Run();
};

#endif //__XR_BASE_H__
