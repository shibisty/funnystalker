#pragma once
// net747 (U1, doc/ui_plan.md): новый интерфейс клиента - RmlUi (документы RML/RCSS) + QuickJS-ng (скрипты).
// Только клиент: сервер (-headless) модуль не поднимает. Ключ -noui_rml выключает его целиком.
// U1 - библиотеки, шрифты, движок JS; отрисовка и ввод - U2, привязка JS - U3.

#include "xrCore/xr_types.h"

#ifdef XRAY_STATIC_BUILD
#    define XRUI_API
#else
#    ifdef XRUI_EXPORTS
#        define XRUI_API XR_EXPORT
#    else
#        define XRUI_API XR_IMPORT
#    endif
#endif

namespace xray::ui
{
struct Info
{
    pcstr rmlui;   // версия RmlUi
    pcstr quickjs; // версия QuickJS-ng
    u32 fonts;     // загружено начертаний из gamedata\ui\fonts
    float init_ms; // время Initialize
    bool active;   // поднят (не -noui_rml и без ошибок)
};

// Поднять RmlUi, шрифты и движок JS. false - выключен ключом или не поднялся (причина - в логе).
XRUI_API bool Initialize();
// Освободить всё; повторный вызов и вызов без Initialize - ничего не делают.
XRUI_API void Shutdown();
XRUI_API bool IsActive();
XRUI_API Info GetInfo();
} // namespace xray::ui
