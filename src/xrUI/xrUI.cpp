// net747 (U1, doc/ui_plan.md): модуль нового интерфейса - RmlUi 6.3 + QuickJS-ng 0.17.0.
// Здесь: интерфейсы RmlUi к движку (время, лог, файлы через FS), шрифты из gamedata\ui\fonts,
// движок JS с пределами памяти и стека. Контекстов и отрисовки ещё нет (U2), привязки JS - тоже (U3).
// Сначала библиотеки: макросы платформы движка (NONE, TRUE, CONST в PlatformLinux.inl) ломают их заголовки.
#include <RmlUi/Core.h>
#include <quickjs.h>

#include "Common/Common.hpp"
#include "xrCore/xrCore.h"

#include "xrUI.h"

#include <chrono>
#include <cstdio> // SEEK_*

namespace xray::ui
{
namespace
{
// net749: корень документов и шрифтов - gamedata\ui. $game_data$ в fsgame.ltx не рекурсивный (сканируются только
// папки со своими псевдонимами: ai, levels, meshes...) - свой псевдоним $game_ui$ с рекурсией, если его нет.
constexpr pcstr UI_ALIAS = "$game_ui$";
constexpr pcstr FONTS_FOLDER = "fonts" DELIMITER;
// Шрифт для символов, которых нет в шрифте документа (кириллица, знаки): PT Sans (OFL), net747.
constexpr pcstr FALLBACK_FONT = "PT_Sans-Web-Regular.ttf";
constexpr size_t JS_MEMORY_LIMIT = 64u << 20; // предохранитель от мода-обжоры
constexpr size_t JS_STACK_LIMIT = 256u << 10; // главный поток: стек 1 МБ, JS - не больше четверти

using Clock = std::chrono::steady_clock;

// Время и лог RmlUi -> движок.
class SystemInterface final : public Rml::SystemInterface
{
    const Clock::time_point m_start = Clock::now();

public:
    double GetElapsedTime() override
    {
        return std::chrono::duration<double>(Clock::now() - m_start).count();
    }

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override
    {
        switch (type)
        {
        case Rml::Log::LT_ERROR:
        case Rml::Log::LT_ASSERT:  Msg("! [ui] %s", message.c_str()); break;
        case Rml::Log::LT_WARNING: Msg("~ [ui] %s", message.c_str()); break;
        case Rml::Log::LT_INFO:
        case Rml::Log::LT_ALWAYS:  Msg("* [ui] %s", message.c_str()); break;
        default:                   break; // LT_DEBUG - молча
        }
        return true;
    }
};

// Файлы RmlUi -> файловая система движка ($game_ui$ = gamedata\ui).
// Путь RmlUi - относительно gamedata\ui, с '/' (как в RML: "fonts/x.ttf").
class FileInterface final : public Rml::FileInterface
{
    struct File
    {
        IReader* reader;
    };

public:
    Rml::FileHandle Open(const Rml::String& path) override
    {
        string_path name;
        xr_strcpy(name, path.c_str());
        for (char* c = name; *c; ++c)
            if (*c == '/' || *c == '\\')
                *c = _DELIMITER;
        if (!FS.exist(UI_ALIAS, name))
            return 0;
        IReader* reader = FS.r_open(UI_ALIAS, name);
        if (!reader)
            return 0;
        return reinterpret_cast<Rml::FileHandle>(new File{ reader });
    }

    void Close(Rml::FileHandle handle) override
    {
        auto* file = reinterpret_cast<File*>(handle);
        FS.r_close(file->reader);
        delete file;
    }

    size_t Read(void* buffer, size_t size, Rml::FileHandle handle) override
    {
        IReader* r = reinterpret_cast<File*>(handle)->reader;
        const size_t n = std::min(size, size_t(r->elapsed()));
        r->r(buffer, n);
        return n;
    }

    bool Seek(Rml::FileHandle handle, long offset, int origin) override
    {
        IReader* r = reinterpret_cast<File*>(handle)->reader;
        long base = 0;
        switch (origin)
        {
        case SEEK_SET: base = 0; break;
        case SEEK_CUR: base = long(r->tell()); break;
        case SEEK_END: base = long(r->length()); break;
        default:       return false;
        }
        const long pos = base + offset;
        if (pos < 0 || pos > long(r->length()))
            return false;
        r->seek(size_t(pos));
        return true;
    }

    size_t Tell(Rml::FileHandle handle) override
    {
        return reinterpret_cast<File*>(handle)->reader->tell();
    }

    size_t Length(Rml::FileHandle handle) override
    {
        return reinterpret_cast<File*>(handle)->reader->length();
    }
};

struct State
{
    SystemInterface system;
    FileInterface files;
    JSRuntime* js_runtime{};
    JSContext* js{};
    Info info{};
    bool rml_initialised{};
};

State* g_state = nullptr;

u32 load_fonts()
{
    u32 loaded = 0;
    xr_vector<pstr>* list = FS.file_list_open(UI_ALIAS, FONTS_FOLDER, FS_ListFiles);
    if (!list)
    {
        Msg("! [ui] no fonts: folder gamedata\\ui\\%s is missing", FONTS_FOLDER);
        return 0;
    }
    for (pcstr name : *list)
    {
        pcstr ext = strext(name);
        if (!ext || (xr_stricmp(ext, ".ttf") != 0 && xr_stricmp(ext, ".otf") != 0))
            continue;
        const Rml::String path = Rml::String("fonts/") + name;
        const bool fallback = xr_stricmp(name, FALLBACK_FONT) == 0;
        if (Rml::LoadFontFace(path, fallback))
            ++loaded;
        else
            Msg("! [ui] font '%s' failed to load", path.c_str());
    }
    FS.file_list_close(list);
    return loaded;
}

bool start_js(State& s)
{
    s.js_runtime = JS_NewRuntime();
    if (!s.js_runtime)
        return false;
    JS_SetMemoryLimit(s.js_runtime, JS_MEMORY_LIMIT);
    JS_SetMaxStackSize(s.js_runtime, JS_STACK_LIMIT);
    s.js = JS_NewContext(s.js_runtime);
    if (!s.js)
        return false;

    // проверка: движок считает и возвращает строку
    constexpr char probe[] = "String(6 * 7)";
    JSValue v = JS_Eval(s.js, probe, sizeof(probe) - 1, "<probe>", JS_EVAL_TYPE_GLOBAL);
    bool ok = false;
    if (!JS_IsException(v))
    {
        pcstr str = JS_ToCString(s.js, v);
        ok = str && xr_strcmp(str, "42") == 0;
        JS_FreeCString(s.js, str);
    }
    JS_FreeValue(s.js, v);
    return ok;
}
} // namespace

bool Initialize()
{
    if (g_state)
        return g_state->info.active;
    if (strstr(Core.Params, "-noui_rml"))
    {
        Msg("* [ui] new UI is disabled (-noui_rml)");
        return false;
    }

    const auto start = Clock::now();
    if (!FS.path_exist(UI_ALIAS))
        FS.append_path(UI_ALIAS, FS.get_path("$game_data$")->m_Path, "ui" DELIMITER, true);
    g_state = xr_new<State>();
    State& s = *g_state;
    s.info.rmlui = "?";
    s.info.quickjs = JS_GetVersion();

    Rml::SetSystemInterface(&s.system);
    Rml::SetFileInterface(&s.files);
    s.rml_initialised = Rml::Initialise();
    if (!s.rml_initialised)
    {
        Msg("! [ui] RmlUi failed to initialise - new UI is off");
        Shutdown();
        return false;
    }
    static Rml::String rml_version; // строка живёт до выхода (Info::rmlui)
    rml_version = Rml::GetVersion();
    s.info.rmlui = rml_version.c_str();

    s.info.fonts = load_fonts();
    if (!start_js(s))
    {
        Msg("! [ui] QuickJS-ng failed to start - new UI is off");
        Shutdown();
        return false;
    }

    s.info.init_ms = std::chrono::duration<float, std::milli>(Clock::now() - start).count();
    s.info.active = true;
    Msg("* [ui] RmlUi %s, QuickJS-ng %s: %u font face(s), %.1f ms", s.info.rmlui, s.info.quickjs, s.info.fonts, s.info.init_ms);
    return true;
}

void Shutdown()
{
    if (!g_state)
        return;
    State& s = *g_state;
    if (s.js)
        JS_FreeContext(s.js);
    if (s.js_runtime)
        JS_FreeRuntime(s.js_runtime);
    if (s.rml_initialised)
        Rml::Shutdown();
    xr_delete(g_state);
}

bool IsActive()
{
    return g_state && g_state->info.active;
}

Info GetInfo()
{
    if (g_state)
        return g_state->info;
    Info off{};
    off.rmlui = "";
    off.quickjs = "";
    return off;
}
} // namespace xray::ui
