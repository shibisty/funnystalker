#include "stdafx.h"
#include "embed.h"
#include "Engine/xrEngine/x_ray.h"

namespace xr
{
std::string Engine::CommandLine(const EngineDesc& d)
{
    std::string s = d.command_line ? d.command_line : "";
    auto add = [&s](const char* key) {
        if (s.find(key) != std::string::npos)
            return;
        if (!s.empty() && s.back() != ' ')
            s += ' ';
        s += key;
    };
    if (d.window == EngineDesc::Window::None)
        add("-headless");
    if (d.window == EngineDesc::Window::Hidden)
        add("-hidden"); // net1173: окно скрыто, кадр рисуется (xrFrame, Preview); -headless рисовать не стал бы
    if (d.render == EngineDesc::Render::Null)
        add("-rnull");
    if (d.device == EngineDesc::Device::Software)
        add("-dg_software"); // net1173: WARP / lavapipe - кадр без видеокарты
    if (d.console == EngineDesc::Console::Stdio)
        add("-console_stdio");
    if (!d.sound)
        add("-nosound");
    if (!d.input)
        add("-i");
    if (!d.ui)
        add("-noui_rml");
    if (!d.game)
        add("-nogame");
    if (d.api && *d.api)
    {
        add("-r_api");
        s += ' ';
        s += d.api;
    }
    if (d.fsltx && *d.fsltx)
    {
        add("-fsltx");
        s += ' ';
        s += d.fsltx;
    }
    return s;
}

Engine* Engine::Create(const EngineDesc& desc, GameModule* game, const RendererModuleList& modules, ISoundModule* sound)
{
    auto* e = new Engine();
    e->m_command_line = CommandLine(desc);
    // До CApplication: его конструктор доходит до CRenderDevice::Initialize(), где окно хоста и принимается, а
    // Device.IsEmbedded() решает про заставку и обработчики падений процесса (см. xrSdk).
    Device.SetHostWindowHandle(desc.host_window);
    e->m_app = xr_new<CApplication>(e->m_command_line.c_str(), desc.game ? game : nullptr, modules, sound);
    return e;
}

Engine::~Engine()
{
    if (m_app && m_begun)
        m_app->End();
    xr_delete(m_app);
}

int Engine::Run()
{
    // CApplication::Run сам делает Begin/End
    const int r = m_app->Run();
    m_begun = false;
    return r;
}

void Engine::Begin()
{
    m_app->Begin();
    m_begun = true;
}

void Engine::Frame() { m_app->Frame(); }

void Engine::End()
{
    if (m_begun)
        m_app->End();
    m_begun = false;
}

bool Engine::ExitRequested() const { return m_app->ExitRequested(); }

bool Engine::Console(const char* command) { return ExecuteConsoleCommand(command); }
} // namespace xr
