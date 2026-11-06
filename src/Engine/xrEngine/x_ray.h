#ifndef __X_RAY_H__
#define __X_RAY_H__

#include <mutex>
#include <array>

#include "Engine/xrEngine/Engine.h"

struct SDL_Window;
struct SDL_Surface;

namespace discord
{
class Core;
}

// definition
class ENGINE_API CApplication final
{
    SDL_Window* m_window{};
    std::thread m_splash_thread;
    std::atomic_bool m_should_exit;

    SDL_Surface* m_surface;

private:
    std::mutex m_discord_lock;
    discord::Core* m_discord_core{};

private:
    GameModule* m_game_module{};

private:
    void SplashProc();

    void ShowSplash(bool topmost);
    void HideSplash();

    void InitializeDiscord();
    void UpdateDiscordStatus();

public:
    // Other
    CApplication(pcstr commandLine, GameModule* game, const RendererModuleList& modules, ISoundModule* sound); // net1175
    ~CApplication();

    // Blocking loop, used by the standalone xrEngine.exe.
    int Run();

    // One iteration of what Run() does: drain window events, then advance
    // one frame. Exposed so an external host (Qt/PyQt) can own the loop.
    // Call Begin() once, then Frame() repeatedly, then End().
    void Begin();
    void Frame();
    void End();
    bool ExitRequested() const;
};

// Queues an engine console command. Wrapped here so that embedding hosts do not
// have to include XR_IOConsole.h, which drags in the input, ImGui and device
// headers. Returns false if the console is not up yet.
ENGINE_API bool ExecuteConsoleCommand(pcstr command);

#endif //__XR_BASE_H__
