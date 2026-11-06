#pragma once
// net1172 (F5.1, doc/framework_plan.md §3.5): API встраивания движка - одна точка подъёма для всех приложений
// (xr_3da, xrSdk, xrServer, дальше xrFrame и Preview). Описание EngineDesc переводится в ключи командной строки в
// одном месте (CommandLine), а не читается по модулям; сам движок - по-прежнему CApplication (x_ray.h).
#include "Engine/xrEngine/engine_api.h"
#include "Engine/xrEngine/api/engine/EngineModules.h" // RendererModuleList, GameModule
#include <string>

class CApplication;
class ISoundModule;

namespace xr
{
struct EngineDesc
{
    // Окно: Native - обычное окно SDL (игра); Hidden - окно есть, но не показывается, кадр рисуется (-hidden:
    // Preview, xrFrame); None - без окна и без устройства (-headless, рендер null - сервер).
    enum class Window { Native, Hidden, None };
    enum class Render { DG, Null }; // Null возможен только с Window::None (сервер)
    enum class Device { Auto, Software }; // Software - программный адаптер (WARP на Windows, lavapipe на Linux): -dg_software
    enum class Console { Game, Stdio }; // Stdio - лог в stdout, команды из stdin (консольное приложение)

    Window window = Window::Native;
    Render render = Render::DG;
    Device device = Device::Auto;
    Console console = Console::Game;
    const char* api = nullptr; // d3d12 | vulkan | d3d11 -> -r_api
    bool sound = true; // false -> -nosound
    bool input = true; // false -> -i (ввод не захватывается)
    bool ui = true; // false -> -noui_rml
    bool game = true; // false -> -nogame (движок без xrGame)
    const char* fsltx = nullptr; // -fsltx <путь>
    const char* command_line = ""; // остальные ключи как есть (идут первыми)
    void* host_window = nullptr; // окно хоста (Qt/PyQt) - движок рисует в него (xrSdk)
};

class ENGINE_API Engine
{
public:
    // Командная строка движка из описания: command_line + ключи по полям.
    static std::string CommandLine(const EngineDesc& desc);

    // Поднять движок. game - модуль игры (&xrGame) или nullptr; modules - модули рендера, которые знает приложение.
    // Begin() не зовётся: для блокирующего запуска - Run(), для хоста со своим циклом - Begin/Frame/End.
    // sound - модуль звука приложения (xrSound_Module() из xrSound; CoreNull внутри него при -nosound)
    static Engine* Create(const EngineDesc& desc, GameModule* game, const RendererModuleList& modules, ISoundModule* sound);
    ~Engine();

    int Run(); // Begin + кадры до выхода + End
    void Begin();
    void Frame();
    void End();
    bool ExitRequested() const;

    bool Console(const char* command); // команда консоли движка (false - консоль ещё не поднята)
    CApplication& App() { return *m_app; }
    const std::string& CommandLineUsed() const { return m_command_line; }

private:
    Engine() = default;
    CApplication* m_app{};
    std::string m_command_line;
    bool m_begun{};
};
} // namespace xr
