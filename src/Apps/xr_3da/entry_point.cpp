#include "stdafx.h"

#include "Engine/xrEngine/x_ray.h"
#include "Engine/xrEngine/embed/embed.h" // net1172
#include "Engine/xrEngine/api/sound/Sound.h" // net1175: xrSound_Module()
#include "Game/xrGame/xrGame.h"
#include "Engine/xrEngine/api/render/xrRender.h"
#include "Core/xrCore/CrashReport.h" // net766

#if !defined(XR_PLATFORM_WINDOWS)
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <getopt.h>
#endif

// Always request high performance GPU
extern "C"
{
// https://docs.nvidia.com/gameworks/content/technologies/desktop/optimus.htm
XR_EXPORT u32 NvOptimusEnablement = 0x00000001; // NVIDIA Optimus

// https://gpuopen.com/amdpowerxpressrequesthighperformance/
XR_EXPORT u32 AmdPowerXpressRequestHighPerformance = 0x00000001; // PowerXpress or Hybrid Graphics

#if defined(XR_PLATFORM_WINDOWS)
// net870 (H.3 шаг 3): Agility SDK - ядро D3D12 из bin\D3D12\ (D3D12Core.dll, d3d12SDKLayers.dll; sdk\binaries\x64\D3D12).
// Версия = D3D12_SDK_VERSION комплекта (1.614.0 -> 614). Нет папки или старая ОС - тихо берётся системный D3D12
XR_EXPORT extern const u32 D3D12SDKVersion = 614;
XR_EXPORT extern const char* D3D12SDKPath = ".\\D3D12\\";
#endif
}

// net774 (A3.0): набор модулей рендера - XR_RENDERERS (xray_build.props); без него (CMake) - все.
// net1170 (F4a): остались два модуля - xrRender (DG: Diligent, d3d12/vulkan) и xrRenderNull; GL и старый R4 сняты
#ifndef XR_RENDERERS_SELECTED
#   ifdef XR_PLATFORM_WINDOWS
#       define XR_WITH_RENDER_DG
#   endif
#   define XR_WITH_RENDER_NULL
#endif

RendererModuleList s_render_modules =
{
#if defined(XR_PLATFORM_WINDOWS) && defined(XR_WITH_RENDER_DG)
    xray::render::render_dg::GetRendererModule(), // net418 (B4): DG, ключ -rdg
#endif
#if defined(XR_PLATFORM_WINDOWS) && defined(XR_WITH_RENDER_NG)
    xray::render::render_ng::GetRendererModule(), // net1372 (NG0): рендер нового поколения, ключ -rng
#endif
#ifdef XR_WITH_RENDER_NULL
    xray::render::render_null::GetRendererModule(), // net359: сервер по -rnull
#endif
};

struct tracy_raii
{
    ~tracy_raii()
    {
#ifdef TRACY_ENABLE
        tracy::GetProfiler().RequestShutdown();
        while (!tracy::GetProfiler().HasShutdownFinished())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
#endif
    }
};

int entry_point(pcstr commandLine)
{
    tracy_raii raii;
    auto* game = strstr(commandLine, "-nogame") ? nullptr : &xrGame;

    // net1172 (F5.1): через API встраивания (Engine/xrEngine/embed) - та же CApplication, но ключи и окно собирает
    // одно место для всех приложений (xr_3da, xrSdk, xrServer)
    xr::EngineDesc desc;
    desc.command_line = commandLine;
    xr::Engine* engine = xr::Engine::Create(desc, game, s_render_modules, xrSound_Module());
    const int result = engine->Run();
    delete engine;
    return result;
}

#if defined(XR_PLATFORM_WINDOWS)
int StackoverflowFilter(const int exceptionCode)
{
    if (exceptionCode == EXCEPTION_STACK_OVERFLOW)
        return EXCEPTION_EXECUTE_HANDLER;
    return EXCEPTION_CONTINUE_SEARCH;
}

int APIENTRY WinMain(HINSTANCE inst, HINSTANCE prevInst, char* commandLine, int cmdShow)
{
    // net766: помощник сторожа зависаний - снять дамп другого (зависшего) процесса и выйти, движок не поднимаем
    if (strstr(commandLine, "-xr_dump_process"))
        return xray::crash::DumpProcessMain(commandLine);

    int result = 0;
    // BugTrap can't handle stack overflow exception, so handle it here
    __try
    {
        result = entry_point(commandLine);
    }
    __except (StackoverflowFilter(GetExceptionCode()))
    {
        _resetstkoflw();
        FATAL("stack overflow");
    }

    return result;
}
#else
int main(int argc, char *argv[])
{
    int result = EXIT_FAILURE;

    try
    {
        char* commandLine = nullptr;
        int i;
        if(argc > 1)
        {
            size_t sum = 1;
            for(i = 1; i < argc; ++i)
                sum += strlen(argv[i]) + 1;

            commandLine = (char*)xr_malloc(sum);
            ZeroMemory(commandLine, sum);

            for(i = 1; i < argc; ++i)
            {
                strcat(commandLine, argv[i]);
                strcat(commandLine, " ");
            }

            result = entry_point(commandLine);

            xr_free(commandLine);
        }
        else
            result = entry_point("");
    }
    catch (const std::overflow_error& e)
    {
        _resetstkoflw();
        FATAL_F("stack overflow: %s", e.what());
    }
    catch (const std::runtime_error& e)
    {
        FATAL_F("runtime error: %s", e.what());
    }
    catch (const std::exception& e)
    {
        FATAL_F("exception: %s", e.what());
    }
    catch (...)
    {
    // this executes if f() throws std::string or int or any other unrelated type
    }

    return result;
}
#endif
