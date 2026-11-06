// net1172 (F5.1, doc/framework_plan.md §3.6): xrServer - сервер как консольное приложение. Тот же движок и та же игра,
// что у xr_3da -headless, но: процесс консольный (SUBSYSTEM:CONSOLE / обычный бинарник Linux), без окна SDL и без
// устройства (рендер null), лог - в stdout, команды консоли движка - из stdin, Ctrl+C / закрытие stdin - quit.
// Ключи -headless -rnull -nosound -i -noui_rml -console_stdio выставляет xr::EngineDesc; остальная командная строка
// (-cop, -fsltx, -start server(...) client(...), -spawn_vehicle...) - как у xr_3da (doc/launch_params.md).
//   xrServer.exe -cop -start server(all/single/alife/listen) client(localhost)
#include "stdafx.h"
#include "Engine/xrEngine/x_ray.h"
#include "Engine/xrEngine/embed/embed.h"
#include "Engine/xrEngine/api/sound/Sound.h" // net1175: xrSound_Module()
#include "Game/xrGame/xrGame.h"
#include "Engine/xrEngine/api/render/xrRender.h"
#include "Core/xrCore/CrashReport.h"
#include <cstdio>
#include <string>

// Серверу нужен только null-рендер (модели на ЦП, без устройства)
static RendererModuleList s_render_modules = {
    xray::render::render_null::GetRendererModule(),
};

static int server_main(const std::string& command_line)
{
    xr::EngineDesc desc;
    desc.window = xr::EngineDesc::Window::None;
    desc.render = xr::EngineDesc::Render::Null;
    desc.console = xr::EngineDesc::Console::Stdio;
    desc.sound = false;
    desc.input = false;
    desc.ui = false;
    desc.command_line = command_line.c_str();

    xr::Engine* engine = xr::Engine::Create(desc, &xrGame, s_render_modules, xrSound_Module());
    std::printf("xrServer: %s\n", engine->CommandLineUsed().c_str());
    std::fflush(stdout);
    const int result = engine->Run();
    delete engine;
    return result;
}

int main(int argc, char* argv[])
{
    std::string command_line;
    for (int i = 1; i < argc; ++i)
    {
        if (!command_line.empty())
            command_line += ' ';
        command_line += argv[i];
    }
    // net766: помощник сторожа зависаний - как у xr_3da
    if (command_line.find("-xr_dump_process") != std::string::npos)
        return xray::crash::DumpProcessMain(command_line.c_str());
    return server_main(command_line);
}
