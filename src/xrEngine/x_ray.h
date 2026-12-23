#ifndef __X_RAY_H__
#define __X_RAY_H__

#include <array>

#include "xrEngine/Engine.h"
#include "xrEngine/discord_presence.h"

struct SDL_Window;
struct SDL_Surface;

void StartupProfileBegin();
void StartupProfileCheckpoint(pcstr stage);
void StartupProfileMenuRendered();
void StartupProfileFinishAfterPresent();

// definition
class CApplication final
{
    SDL_Window* m_window{};
    std::thread m_splash_thread;
    std::atomic_bool m_should_exit;

    DiscordPresence m_discord;

private:
    void SplashProc();

    void ShowSplash(bool topmost);
    void HideSplash();

public:
    // Other
    explicit CApplication(pcstr commandLine);
    ~CApplication();

    int Run();
};

#endif //__XR_BASE_H__
