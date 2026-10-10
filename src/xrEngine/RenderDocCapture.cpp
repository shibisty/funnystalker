#include "stdafx.h"
// net332 (B1): RenderDoc внутри движка. См. RenderDocCapture.h.
// Раньше загрузка жила в D3DXRenderBase::Create (только DX11, грузила renderdoc.dll всегда,
// когда находила, с проверкой API и стеками) - перенесено сюда, общим для всех рендеров.

#include "RenderDocCapture.h"

#include <ctime>

// net750: RenderDoc - только Debug/Mixed (XR_DIAG); было - всё, кроме Master Gold
#if XR_DIAG && (defined(XR_PLATFORM_WINDOWS) || defined(XR_PLATFORM_LINUX))
#   define XR_USE_RENDERDOC
#endif

#ifdef XR_USE_RENDERDOC
#   include <renderdoc/renderdoc_app.h>
#   if !defined(XR_PLATFORM_WINDOWS)
#       include <dlfcn.h>
#   endif
#endif

namespace rdoc
{
int capture_on_switch = 0;

#ifdef XR_USE_RENDERDOC
namespace
{
RENDERDOC_API_1_6_0* api = nullptr;
int api_version = 0; // eRENDERDOC_API_Version_*, которую дал RenderDoc
u32 known_captures = 0; // сколько файлов уже написано в лог
bool switch_held = false; // кадр до свопа заказан, своп - в следующем кадре
int after_switch_frames = 0; // через сколько кадров снять кадр нового рендера
string64 after_switch_tag{};
string_path capture_dir{};

bool has_key(pcstr key)
{
    if (!Core.Params)
        return false;
    const size_t n = xr_strlen(key);
    for (pcstr p = strstr(Core.Params, key); p; p = strstr(p + 1, key))
    {
        const char c = p[n];
        if (c == 0 || c == ' ' || c == '\t')
            return true;
    }
    return false;
}

void* find_module(bool load)
{
#if defined(XR_PLATFORM_WINDOWS)
    HMODULE m = GetModuleHandleA("renderdoc.dll"); // игра запущена из RenderDoc
    if (!m && load)
    {
        m = LoadLibraryA("renderdoc.dll");
        if (!m)
            m = LoadLibraryA("C:\\Program Files\\RenderDoc\\renderdoc.dll"); // установка по умолчанию
    }
    return m;
#else
    void* m = dlopen("librenderdoc.so", RTLD_NOW | RTLD_NOLOAD);
    if (!m && load)
        m = dlopen("librenderdoc.so", RTLD_NOW);
    return m;
#endif
}

pRENDERDOC_GetAPI get_api_proc(void* module)
{
#if defined(XR_PLATFORM_WINDOWS)
    return reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(static_cast<HMODULE>(module), "RENDERDOC_GetAPI"));
#else
    return reinterpret_cast<pRENDERDOC_GetAPI>(dlsym(module, "RENDERDOC_GetAPI"));
#endif
}

// Имя следующих захватов: <каталог>/<повод>_<дата-время>; RenderDoc добавит _frameN.rdc
void set_template(pcstr reason)
{
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", std::localtime(&now));
    string_path path;
    xr_sprintf(path, "%s%s_%s", capture_dir, reason, stamp);
    api->SetCaptureFilePathTemplate(path);
}
} // namespace

void Initialize()
{
    if (api || GEnv.isDedicatedServer || g_headless)
        return;
    const bool requested = has_key("-renderdoc") || has_key("-renderdoc_debug");
    void* module = find_module(requested);
    if (!module)
    {
        if (requested)
            Msg("! rdoc: RenderDoc not found (renderdoc.dll: PATH, next to exe, C:\\Program Files\\RenderDoc)");
        return;
    }
    const pRENDERDOC_GetAPI get_api = get_api_proc(module);
    if (!get_api)
    {
        Msg("! rdoc: RENDERDOC_GetAPI not found in the RenderDoc module");
        return;
    }
    // 1.6 - заголовок и имя захвата; старые версии RenderDoc - 1.1 (многокадровый захват)
    for (const RENDERDOC_Version version : {eRENDERDOC_API_Version_1_6_0, eRENDERDOC_API_Version_1_1_0})
    {
        if (get_api(version, reinterpret_cast<void**>(&api)) == 1 && api)
        {
            api_version = version;
            break;
        }
        api = nullptr;
    }
    if (!api)
    {
        Msg("! rdoc: RenderDoc is too old - API 1.1 or newer is required");
        return;
    }

    api->UnloadCrashHandler(); // отчёты о падениях - наши, не RenderDoc

    FS.update_path(capture_dir, "$app_data_root$", "captures" DELIMITER);
    set_template("capture");

    RENDERDOC_InputButton keys[] = {eRENDERDOC_Key_PrtScrn};
    api->SetCaptureKeys(keys, 1);

    api->SetCaptureOptionU32(eRENDERDOC_Option_DebugOutputMute, 0);
    api->SetCaptureOptionU32(eRENDERDOC_Option_CaptureAllCmdLists, 1);
    const bool debug = has_key("-renderdoc_debug");
    // net332d: все живые ресурсы, а не только тронутые кадром - только в отладке. Замер 29.09:
    // кадр R4 на Затоне с ними - 1,08 ГБ на диске (1,46 ГБ данных), из них команды кадра - 11 МБ
    api->SetCaptureOptionU32(eRENDERDOC_Option_RefAllResources, debug ? 1 : 0);
    if (debug)
    {
        // Всё это действует с создания устройства и на всю сессию - заметно медленнее
        api->SetCaptureOptionU32(eRENDERDOC_Option_APIValidation, 1);
        api->SetCaptureOptionU32(eRENDERDOC_Option_CaptureCallstacks, 1);
        api->SetCaptureOptionU32(eRENDERDOC_Option_VerifyBufferAccess, 1);
    }

    int major = 0, minor = 0, patch = 0;
    api->GetAPIVersion(&major, &minor, &patch);
    known_captures = api->GetNumCaptures();
    Msg("* rdoc: RenderDoc API %d.%d.%d%s, captures -> %s (rdoc_capture, PrtScr)", major, minor, patch,
        debug ? ", debug (validation, callstacks)" : "", capture_dir);
}

bool Available() { return api != nullptr; }

void Capture(u32 frames)
{
    if (!api)
    {
        Msg("! rdoc: RenderDoc is not attached - start with -renderdoc or from RenderDoc");
        return;
    }
    clamp(frames, 1u, 60u);
    set_template("capture");
    if (frames == 1)
        api->TriggerCapture();
    else
        api->TriggerMultiFrameCapture(frames);
    Msg("~ rdoc: capture of %u frame(s) requested", frames);
}

bool HoldRendererSwitch()
{
    if (!api || !capture_on_switch)
        return false;
    if (!switch_held)
    {
        set_template("switch_before");
        api->TriggerCapture(); // этот кадр - ещё прежний рендер
        switch_held = true;
        return true;
    }
    switch_held = false;
    return false;
}

void OnRendererSwitched(pcstr mode)
{
    if (!api || !capture_on_switch)
        return;
    // первые кадры после свопа - подложка и прогрев; снимаем третий
    after_switch_frames = 3;
    xr_sprintf(after_switch_tag, "switch_after_%s", mode ? mode : "renderer");
}

void OnFrame()
{
    if (!api)
        return;
    if (after_switch_frames > 0 && --after_switch_frames == 0)
    {
        set_template(after_switch_tag);
        api->TriggerCapture();
    }
    // новые файлы захватов - в лог (RenderDoc пишет их после Present снятого кадра)
    const u32 count = api->GetNumCaptures();
    for (; known_captures < count; ++known_captures)
    {
        uint32_t length = 0;
        uint64_t timestamp = 0;
        if (!api->GetCapture(known_captures, nullptr, &length, &timestamp) || length > sizeof(string_path))
            continue;
        string_path path;
        api->GetCapture(known_captures, path, &length, &timestamp);
        Msg("~ rdoc: capture %s", path);
    }
}

void LaunchUI()
{
    if (!api)
    {
        Msg("! rdoc: RenderDoc is not attached - start with -renderdoc or from RenderDoc");
        return;
    }
    if (api->IsTargetControlConnected())
    {
        Msg("~ rdoc: RenderDoc UI already connected");
        return;
    }
    string_path last{};
    const u32 count = api->GetNumCaptures();
    uint32_t length = sizeof(last);
    const bool has_last = count && api->GetCapture(count - 1, nullptr, &length, nullptr) &&
        length <= sizeof(last) && api->GetCapture(count - 1, last, &length, nullptr);
    // net332c: захват открывается как обычный файл, без подключения к игре. Подключённый UI
    // считает захваты своими временными и удаляет их с диска при закрытии, если не нажать Save
    // (в прогоне 29.09 так пропали оба файла). Нет захватов - UI подключается к игре.
    // net332e: второй аргумент - командная строка qrenderdoc, не путь: путь с пробелами
    // ("Call of Pripyat") без кавычек разваливался на части, и UI открывался пустым
    string_path cmdline{};
    if (has_last)
        xr_sprintf(cmdline, "\"%s\"", last);
    const u32 pid = api->LaunchReplayUI(has_last ? 0 : 1, has_last ? cmdline : nullptr);
    Msg("~ rdoc: RenderDoc UI %s (pid %u)%s%s", pid ? "started" : "failed to start", pid,
        has_last ? ", opening " : "", has_last ? last : "");
}

void Status()
{
    if (!api)
    {
        Msg("~ rdoc: not attached (start with -renderdoc or from RenderDoc)");
        return;
    }
    int major = 0, minor = 0, patch = 0;
    api->GetAPIVersion(&major, &minor, &patch);
    Msg("~ rdoc: API %d.%d.%d, captures %u, dir %s, capture_on_switch %d, ui %s", major, minor, patch,
        api->GetNumCaptures(), capture_dir, capture_on_switch,
        api->IsTargetControlConnected() ? "connected" : "not connected");
}
#else // XR_USE_RENDERDOC
void Initialize() {}
bool Available() { return false; }
void Capture(u32) { Msg("! rdoc: RenderDoc is not available in this build"); }
bool HoldRendererSwitch() { return false; }
void OnRendererSwitched(pcstr) {}
void OnFrame() {}
void LaunchUI() { Msg("! rdoc: RenderDoc is not available in this build"); }
void Status() { Msg("~ rdoc: not available in this build"); }
#endif // XR_USE_RENDERDOC
} // namespace rdoc
