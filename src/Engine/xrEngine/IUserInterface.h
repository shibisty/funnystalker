#pragma once
// net990 (U7.0, doc/ui_plan.md): интерфейс игрока для движка. Окна и их показ (RmlUi + QuickJS) - модуль xrUICore
// (он сам зависит от движка), поэтому движок зовёт его через этот контракт. Указатель ставит модуль игры
// (xrGameModule::initialize, до Initialize); без модуля игры - nullptr, интерфейса нет.
class XR_NOVTABLE IUserInterface
{
public:
    virtual ~IUserInterface() = default;
    virtual bool Initialize() = 0; // клиент: RmlUi, шрифты, JS (не -headless, не -noui_rml)
    virtual void Shutdown() = 0;
    virtual void RegisterCommands() = 0; // ui_test, ui_open, ui_close, ui_reload, ui_debugger
    virtual void OnDeviceCreate() = 0; // после OnDeviceCreate рендера (и после смены рендера)
    virtual void OnDeviceDestroy() = 0; // до OnDeviceDestroy рендера
    virtual void OnFrame(int width, int height) = 0; // оверлей кадра, до ImGui
};

extern ENGINE_API IUserInterface* g_pUserInterface;
