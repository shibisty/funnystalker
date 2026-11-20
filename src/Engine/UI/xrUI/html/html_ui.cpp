// net747 (U1, doc/ui_plan.md): модуль нового интерфейса - RmlUi 6.3 + QuickJS-ng 0.17.0.
// Здесь: интерфейсы RmlUi к движку (время, лог, файлы через FS), шрифты из gamedata\ui\fonts,
// движок JS с пределами памяти и стека. Контекстов и отрисовки ещё нет (U2), привязки JS - тоже (U3).
// Сначала библиотеки: макросы платформы движка (NONE, TRUE, CONST в PlatformLinux.inl) ломают их заголовки.
#include <RmlUi/Core.h>
#include <RmlUi/Debugger.h>
#include <quickjs.h>

#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/frame_census.h" // net1364: замер RmlUi

#include "html_ui.h" // net990: был xrUI/xrUI.h
#include "js_bind.h" // net966 (U3)
#include "Engine/UI/xrUI/screen/screen_blueprint.h" // net1438 (UI2b): блюпринты экранов
#include "Engine/xrEngine/api/render/RmlRender.h" // net965 (U2)

#include <chrono>
#include <cstdio> // SEEK_*
#include <algorithm>
#include <locale>
#include "Core/xrCore/Text/StringConversion.hpp" // net981
#include <cctype>
#include <unordered_set>
#include <utility>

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
        pcstr src = path.c_str();
        while (*src == '/' || *src == '\\') // net970: "/base.rcss" - от корня gamedata\ui
            ++src;
        xr_strcpy(name, src);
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

// net965 (U2): RmlUi -> рендер движка. Сетки и картинки - свои копии: рендер можно снести и поднять (смена рендера
// на лету, сброс устройства), ручки рендера тогда пересоздаются при следующей отрисовке.
class RenderBridge final : public Rml::RenderInterface
{
    struct Geo
    {
        xr_vector<RmlVertex> vertices;
        xr_vector<int> indices;
        u64 handle{};
    };
    struct Tex
    {
        xr_string engine_name; // текстура движка; пусто - своя картинка
        xr_vector<u8> pixels; // RGBA с умноженной альфой
        int w{}, h{};
        u64 handle{};
    };
    std::unordered_set<Geo*> m_geos;
    std::unordered_set<Tex*> m_texs;
    IRmlRender* m_render{};

    u64 resolve(Tex* t)
    {
        if (!t || !m_render)
            return 0;
        if (!t->handle)
        {
            int w = 0, h = 0;
            t->handle = t->engine_name.empty() ? m_render->CreateTexture(t->pixels.data(), t->w, t->h) :
                                                 m_render->LoadTexture(t->engine_name.c_str(), w, h);
        }
        return t->handle;
    }

public:
    u64 draws{};

    ~RenderBridge() override { Detach(); clear(); }

    void clear()
    {
        for (Geo* g : m_geos)
            delete g;
        for (Tex* t : m_texs)
            delete t;
        m_geos.clear();
        m_texs.clear();
    }

    IRmlRender* render() const { return m_render; }

    void Attach(IRmlRender* r) { m_render = r && r->Available() ? r : nullptr; }

    // отпустить всё у рендера (до его сноса); свои копии остаются
    void Detach()
    {
        if (!m_render)
            return;
        for (Geo* g : m_geos)
            if (g->handle)
                m_render->ReleaseGeometry(std::exchange(g->handle, 0));
        for (Tex* t : m_texs)
            if (t->handle)
                m_render->ReleaseTexture(std::exchange(t->handle, 0));
        m_render = nullptr;
    }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override
    {
        static_assert(sizeof(Rml::Vertex) == sizeof(RmlVertex), "RmlVertex = Rml::Vertex");
        Geo* g = new Geo;
        g->vertices.resize(vertices.size());
        std::memcpy(g->vertices.data(), vertices.data(), vertices.size() * sizeof(RmlVertex));
        g->indices.assign(indices.begin(), indices.end());
        m_geos.insert(g);
        return reinterpret_cast<Rml::CompiledGeometryHandle>(g);
    }

    void RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation, Rml::TextureHandle texture) override
    {
        Geo* g = reinterpret_cast<Geo*>(handle);
        if (!m_render || !g)
            return;
        if (!g->handle)
            g->handle = m_render->CreateGeometry(g->vertices.data(), u32(g->vertices.size()), g->indices.data(), u32(g->indices.size()));
        m_render->Draw(g->handle, translation.x, translation.y, resolve(reinterpret_cast<Tex*>(texture)));
        ++draws;
    }

    void ReleaseGeometry(Rml::CompiledGeometryHandle handle) override
    {
        Geo* g = reinterpret_cast<Geo*>(handle);
        if (!g || !m_geos.erase(g))
            return;
        if (g->handle && m_render)
            m_render->ReleaseGeometry(g->handle);
        delete g;
    }

    // Картинки документа - текстуры движка: "textures/ui/ui_icon_equipment.dds" или "ui/ui_icon_equipment"
    // -> "ui\ui_icon_equipment" (как в шейдерах). PNG и картинки из gamedata\ui - после IM1 (import_plan.md).
    Rml::TextureHandle LoadTexture(Rml::Vector2i& dims, const Rml::String& source) override
    {
        if (!m_render)
            return 0;
        xr_string name = source.c_str();
        // net981: путь из разметки - UTF-8 (имя сохранения кириллицей), файловой системе игры - своя кодировка
        if (std::any_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; }))
        {
            static const std::locale locale("");
            name = StringFromUTF8(name.c_str(), locale);
        }
        for (char& c : name)
            c = c == '/' ? '\\' : char(std::tolower(static_cast<unsigned char>(c)));
        while (!name.empty() && name.front() == '\\')
            name.erase(0, 1);
        // относительный путь RmlUi склеивает с папкой документа ("test/textures/ui/x.dds") - берём после "textures\\"
        if (const size_t at = name.find("textures\\"); at != xr_string::npos && (at == 0 || name[at - 1] == '\\'))
            name.erase(0, at + 9);
        if (const size_t dot = name.rfind('.'); dot != xr_string::npos && name.find('\\', dot) == xr_string::npos)
            name.erase(dot);
        int w = 0, h = 0;
        const u64 handle = m_render->LoadTexture(name.c_str(), w, h);
        if (!handle)
        {
            Msg("! [ui] texture '%s' (%s) not found", source.c_str(), name.c_str());
            return 0;
        }
        Tex* t = new Tex;
        t->engine_name = name;
        t->w = w;
        t->h = h;
        t->handle = handle;
        m_texs.insert(t);
        dims = {w, h};
        return reinterpret_cast<Rml::TextureHandle>(t);
    }

    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dims) override
    {
        Tex* t = new Tex;
        t->pixels.assign(source.begin(), source.end());
        t->w = dims.x;
        t->h = dims.y;
        m_texs.insert(t);
        return reinterpret_cast<Rml::TextureHandle>(t);
    }

    void ReleaseTexture(Rml::TextureHandle handle) override
    {
        Tex* t = reinterpret_cast<Tex*>(handle);
        if (!t || !m_texs.erase(t))
            return;
        if (t->handle && m_render)
            m_render->ReleaseTexture(t->handle);
        delete t;
    }

    void EnableScissorRegion(bool enable) override
    {
        if (m_render && !enable)
            m_render->SetScissor(false, 0, 0, 0, 0);
    }

    void SetScissorRegion(Rml::Rectanglei region) override
    {
        if (m_render)
            m_render->SetScissor(true, region.Left(), region.Top(), region.Width(), region.Height());
    }

    void SetTransform(const Rml::Matrix4f* transform) override
    {
        if (m_render)
            m_render->SetTransform(transform ? transform->data() : nullptr);
    }
};

// net965 (U2): документы без JS (до U3): onclick="close" - закрыть свой документ; "console:<команда>" - консоль;
// "toggle:<путь>" - открыть/закрыть другой документ.
class SimpleListener final : public Rml::EventListener
{
    Rml::String m_action;

public:
    explicit SimpleListener(const Rml::String& action) : m_action(action) {}
    void ProcessEvent(Rml::Event& event) override;
    void OnDetach(Rml::Element*) override { delete this; }
};

class SimpleListenerInstancer final : public Rml::EventListenerInstancer
{
public:
    Rml::EventListener* InstanceEventListener(const Rml::String& value, Rml::Element* element) override
    {
        // net966 (U3): простые действия - без JS; остальное - код JS (onclick="buy(3)")
        if (value == "close" || value.rfind("console:", 0) == 0 || value.rfind("toggle:", 0) == 0)
            return new SimpleListener(value);
        return js::inline_listener(value, element);
    }
};

struct State
{
    SystemInterface system;
    FileInterface files;
    RenderBridge render;
    SimpleListenerInstancer listeners;
    Rml::Context* context{};
    xr_vector<std::pair<xr_string, Rml::ElementDocument*>> documents;
    CommandHandler commands{};
    bool debugger{};
    int modifiers{}; // Rml::Input::KeyModifier
    int mouse_x{}, mouse_y{};
    float cursor_x{}, cursor_y{}; // net968: свой курсор (пиксели контекста)
    Rml::ElementDocument* cursor{}; // документ-курсор: поверх всех, pointer-events: none
    u64 frames{};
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

} // namespace

namespace
{
bool game_access(Rml::ElementDocument* doc, const char* name, bool action); // net1443: ниже, у реестра экранов
}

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
    s.info.quickjs = js::version();

    Rml::SetSystemInterface(&s.system);
    Rml::SetFileInterface(&s.files);
    Rml::SetRenderInterface(&s.render); // net965 (U2): рендер подключается позже (SetRender)
    Rml::Factory::RegisterEventListenerInstancer(&s.listeners);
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
    Rml::Factory::RegisterElementInstancer("body", js::document_instancer()); // net966 (U3): <script> - JS
    if (!js::init())
    {
        Msg("! [ui] QuickJS-ng failed to start - new UI is off");
        Shutdown();
        return false;
    }

    js::set_game_access(game_access); // net1443 (UI2c): права документов - по описаниям экранов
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
    if (s.context)
    {
        if (s.debugger)
            Rml::Debugger::Shutdown();
        Rml::RemoveContext(s.context->GetName());
        s.context = nullptr;
        s.cursor = nullptr;
        s.documents.clear();
    }
    js::shutdown(); // net966: после контекста RmlUi (слушатели и модели уже отцеплены)
    if (s.rml_initialised)
        Rml::Shutdown();
    if (s.render.draws)
        Msg("* [ui] RmlUi: %llu frame(s), %llu draw call(s)", (unsigned long long)s.frames, (unsigned long long)s.render.draws);
    s.render.Detach();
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

// ---------------------------------------------------------------------------------------------------------------
// net965 (U2): отрисовка и ввод
namespace
{
Rml::Context* context(int width = 0, int height = 0)
{
    if (!g_state || !g_state->info.active)
        return nullptr;
    State& s = *g_state;
    if (!s.context && width > 0 && height > 0)
    {
        s.context = Rml::CreateContext("main", {width, height}, &s.render);
        js::set_context(s.context); // net966: модели данных из JS
    }
    return s.context;
}

Rml::Input::KeyIdentifier key_of(int sc)
{
    using namespace Rml::Input;
    if (sc >= 4 && sc <= 29)
        return KeyIdentifier(KI_A + (sc - 4));
    if (sc >= 30 && sc <= 38)
        return KeyIdentifier(KI_1 + (sc - 30));
    if (sc == 39)
        return KI_0;
    if (sc >= 58 && sc <= 69)
        return KeyIdentifier(KI_F1 + (sc - 58));
    switch (sc)
    {
    case 40: return KI_RETURN;
    case 41: return KI_ESCAPE;
    case 42: return KI_BACK;
    case 43: return KI_TAB;
    case 44: return KI_SPACE;
    case 73: return KI_INSERT;
    case 74: return KI_HOME;
    case 75: return KI_PRIOR;
    case 76: return KI_DELETE;
    case 77: return KI_END;
    case 78: return KI_NEXT;
    case 79: return KI_RIGHT;
    case 80: return KI_LEFT;
    case 81: return KI_DOWN;
    case 82: return KI_UP;
    case 88: return KI_NUMPADENTER;
    case 224: return KI_LCONTROL;
    case 225: return KI_LSHIFT;
    case 226: return KI_LMENU;
    case 228: return KI_RCONTROL;
    case 229: return KI_RSHIFT;
    case 230: return KI_RMENU;
    default: return KI_UNKNOWN;
    }
}

int modifier_of(int sc)
{
    switch (sc)
    {
    case 224: case 228: return Rml::Input::KM_CTRL;
    case 225: case 229: return Rml::Input::KM_SHIFT;
    case 226: case 230: return Rml::Input::KM_ALT;
    default: return 0;
    }
}

pcstr g_opening_path = nullptr; // net1443: документ, чьи скрипты выполняются при загрузке (в списке открытых его ещё нет)

Rml::ElementDocument* open(pcstr path)
{
    Rml::Context* ctx = context();
    if (!ctx)
        return nullptr;
    g_opening_path = path;
    Rml::ElementDocument* doc = ctx->LoadDocument(path);
    g_opening_path = nullptr;
    if (!doc)
    {
        Msg("! [ui] document '%s' failed to load", path);
        return nullptr;
    }
    // net975 (U5.3): пассивный документ (<body data-passive>, HUD) - без фокуса, под остальными, ввод не забирает
    if (doc->HasAttribute("data-passive"))
    {
        doc->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        doc->PushToBack();
    }
    else
        doc->Show();
    g_state->documents.emplace_back(path, doc);
    return doc;
}

bool passive(const Rml::ElementDocument* doc) { return doc && doc->HasAttribute("data-passive"); }

void close_doc(Rml::ElementDocument* doc)
{
    auto& docs = g_state->documents;
    for (auto it = docs.begin(); it != docs.end(); ++it)
        if (it->second == doc)
        {
            docs.erase(it);
            break;
        }
    js::document_closed(doc); // net1442: таймеры и подписки на модели игры уходят вместе с документом
    doc->Close();
}
} // namespace

// net966 (U3): внутренние - для привязки JS (js_bind.cpp)
void ExecuteCommand(pcstr command)
{
    if (g_state && g_state->commands && command && *command)
        g_state->commands(command);
}

bool IsDocumentOpen(pcstr path)
{
    if (g_state && path)
        for (auto& [p, doc] : g_state->documents)
            if (p == path)
                return true;
    return false;
}

void CloseDocumentElement(Rml::ElementDocument* doc)
{
    if (g_state && doc)
        close_doc(doc);
}

void SimpleListener::ProcessEvent(Rml::Event& event)
{
    if (!g_state)
        return;
    const Rml::String& a = m_action;
    if (a == "close")
    {
        if (Rml::Element* target = event.GetCurrentElement())
            if (Rml::ElementDocument* doc = target->GetOwnerDocument())
                close_doc(doc);
    }
    else if (a.rfind("console:", 0) == 0)
    {
        if (g_state->commands)
            g_state->commands(a.c_str() + 8);
    }
    else if (a.rfind("toggle:", 0) == 0)
        ToggleDocument(a.c_str() + 7);
    else
        Msg("~ [ui] unknown action '%s' (U2: close, console:<cmd>, toggle:<path>; JS - U3)", a.c_str());
}

void SetRender(IRmlRender* render)
{
    if (!g_state)
        return;
    g_state->render.Detach();
    if (render)
        g_state->render.Attach(render);
}

void Frame(int width, int height)
{
    if (!g_state || !g_state->render.render() || width <= 0 || height <= 0)
        return;
    State& s = *g_state;
    Rml::Context* ctx = context(width, height);
    if (!ctx)
        return;
    if (ctx->GetDimensions() != Rml::Vector2i(width, height))
        ctx->SetDimensions({width, height});
    // масштаб под разрешение вместо пар *_16.xml: 1 dp = 1 пиксель при высоте 1080
    ctx->SetDensityIndependentPixelRatio(std::clamp(float(height) / 1080.f, 0.5f, 4.f));
    {
        frame_census::Scope z("rml", "js_frame"); // net1364
        js::frame(); // net966: таймеры, requestAnimationFrame, задания Promise
    }
    {
        frame_census::Scope z("rml", "ctx_update"); // net1364: стили и раскладка RmlUi
        ctx->Update();
    }
    js::after_update();
    // net968: свой курсор - виден, пока интерфейс забирает ввод
    if (!s.cursor)
    {
        static constexpr char cursor_rml[] = R"(<rml><head><style>
            body { position: absolute; left: 0; top: 0; width: 28dp; height: 28dp; margin: 0; padding: 0;
                   pointer-events: none; z-index: 10000; decorator: image(/textures/ui/ui_ani_cursor_01.dds); }
            </style></head><body/></rml>)";
        s.cursor = ctx->LoadDocumentFromMemory(cursor_rml, "[cursor]");
    }
    if (s.cursor)
    {
        if (WantsInput())
        {
            s.cursor->SetProperty("left", Rml::String(std::to_string(int(s.cursor_x)).c_str()) + "px");
            s.cursor->SetProperty("top", Rml::String(std::to_string(int(s.cursor_y)).c_str()) + "px");
            if (!s.cursor->IsVisible())
                s.cursor->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
            s.cursor->PullToFront();
        }
        else if (s.cursor->IsVisible())
            s.cursor->Hide();
    }
    if (s.documents.empty() && !s.debugger)
        return; // нечего рисовать - рендер не трогаем
    IRmlRender* r = s.render.render();
    r->BeginFrame(width, height);
    {
        frame_census::Scope z("rml", "ctx_render"); // net1364: обход дерева и вызовы рендера (команды DG)
        ctx->Render();
    }
    r->EndFrame();
    ++s.frames;
}

bool ToggleDocument(pcstr path)
{
    if (!g_state || !path || !*path)
        return false;
    for (auto& [p, doc] : g_state->documents)
        if (p == path)
        {
            close_doc(doc);
            return false;
        }
    if (!context())
    {
        Msg("! [ui] no UI context yet (renderer without RmlUi support? only DG draws the new UI)");
        return false;
    }
    return open(path) != nullptr;
}

void CloseAll()
{
    if (!g_state)
        return;
    // net975: пассивные (HUD) остаются - их закрывает тот, кто открыл
    for (size_t i = g_state->documents.size(); i-- > 0;)
        if (i < g_state->documents.size() && !passive(g_state->documents[i].second))
            close_doc(g_state->documents[i].second);
}

void Reload()
{
    if (!g_state || !context())
        return;
    xr_vector<xr_string> paths;
    for (auto& [p, doc] : g_state->documents)
        paths.push_back(p);
    while (!g_state->documents.empty()) // все, и пассивные
        close_doc(g_state->documents.back().second);
    g_state->context->Update(); // закрытые документы уходят на Update
    js::reset(); // net966: модели, таймеры, модули - заново
    ReloadScreens(); // net1438: и описания экранов
    Rml::Factory::ClearStyleSheetCache();
    Rml::Factory::ClearTemplateCache();
    for (const xr_string& p : paths)
        open(p.c_str());
    Msg("* [ui] reloaded %u document(s)", u32(paths.size()));
}

void ToggleDebugger()
{
    Rml::Context* ctx = context();
    if (!ctx)
        return;
    State& s = *g_state;
    if (!s.debugger)
    {
        s.debugger = Rml::Debugger::Initialise(ctx);
        if (!s.debugger)
            return;
    }
    Rml::Debugger::SetVisible(!Rml::Debugger::IsVisible());
}

bool WantsInput()
{
    if (!g_state || !g_state->context)
        return false;
    if (g_state->debugger && Rml::Debugger::IsVisible())
        return true;
    for (auto& [p, doc] : g_state->documents)
        if (!passive(doc)) // net975: HUD ввод не забирает
            return true;
    return false;
}

void InputMouseMove(int x, int y)
{
    if (Rml::Context* ctx = context())
    {
        g_state->mouse_x = x;
        g_state->mouse_y = y;
        ctx->ProcessMouseMove(x, y, g_state->modifiers);
    }
}

void InputMouseDelta(int dx, int dy)
{
    Rml::Context* ctx = context();
    if (!ctx)
        return;
    const Rml::Vector2i dims = ctx->GetDimensions();
    g_state->cursor_x = std::clamp(g_state->cursor_x + float(dx), 0.f, float(std::max(dims.x - 1, 0)));
    g_state->cursor_y = std::clamp(g_state->cursor_y + float(dy), 0.f, float(std::max(dims.y - 1, 0)));
    InputMouseMove(int(g_state->cursor_x), int(g_state->cursor_y));
}

void CenterCursor()
{
    Rml::Context* ctx = context();
    if (!ctx)
        return;
    const Rml::Vector2i dims = ctx->GetDimensions();
    g_state->cursor_x = float(dims.x) * 0.5f;
    g_state->cursor_y = float(dims.y) * 0.5f;
    InputMouseMove(int(g_state->cursor_x), int(g_state->cursor_y));
}

void InputMouseButton(int button, bool down)
{
    if (Rml::Context* ctx = context())
    {
        if (down)
            ctx->ProcessMouseButtonDown(button, g_state->modifiers);
        else
            ctx->ProcessMouseButtonUp(button, g_state->modifiers);
    }
}

void InputMouseWheel(float delta)
{
    if (Rml::Context* ctx = context())
        ctx->ProcessMouseWheel(Rml::Vector2f{0.f, -delta}, g_state->modifiers);
}

void InputKey(int scancode, bool down)
{
    Rml::Context* ctx = context();
    if (!ctx)
        return;
    if (const int m = modifier_of(scancode))
        g_state->modifiers = down ? (g_state->modifiers | m) : (g_state->modifiers & ~m);
    const Rml::Input::KeyIdentifier key = key_of(scancode);
    if (key == Rml::Input::KI_UNKNOWN)
        return;
    if (down)
    {
        ctx->ProcessKeyDown(key, g_state->modifiers);
        if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER)
            ctx->ProcessTextInput('\n');
    }
    else
        ctx->ProcessKeyUp(key, g_state->modifiers);
}

void InputText(pcstr utf8)
{
    if (Rml::Context* ctx = context(); ctx && utf8 && *utf8)
        ctx->ProcessTextInput(Rml::String(utf8));
}

void RegisterGameModel(pcstr name, GameModelBuilder builder) { js::game_register_model(name, builder); }
void RegisterGameActions(pcstr ns, GameActionHandler handler) { js::game_register_actions(ns, handler); }
void UnregisterGame(pcstr name) { js::game_unregister(name); }
void TouchGameModel(pcstr name) { js::game_touch(name); }
void SetCvarHandlers(CvarGet get, CvarInfo info) { js::set_cvar_handlers(get, info); }
void SetCvarList(CvarList list) { js::set_cvar_list(list); } // net994
void SetTranslator(Translator translator) { js::set_translator(translator); }
bool CanRender() { return g_state && g_state->info.active && g_state->render.render() != nullptr; }

namespace
{
Rml::ElementDocument* top_active_document()
{
    if (!g_state)
        return nullptr;
    for (auto it = g_state->documents.rbegin(); it != g_state->documents.rend(); ++it)
        if (!passive(it->second)) // net975: пассивные (HUD) клавиш не получают
            return it->second;
    return nullptr;
}

void run_document_action(Rml::ElementDocument* doc, const Rml::String& action)
{
    if (action == "close")
        close_doc(doc);
    else if (action.rfind("console:", 0) == 0)
        ExecuteCommand(action.c_str() + 8);
    else if (action.rfind("toggle:", 0) == 0)
        ToggleDocument(action.c_str() + 7);
    else if (action != "none")
        js::run_code(action, doc);
}
} // namespace

// net971 (U5.2): Esc - верхнему документу (последний открытый): data-escape у <body> или закрыть
bool HandleEscape()
{
    Rml::ElementDocument* doc = top_active_document();
    if (!doc)
        return false;
    run_document_action(doc, doc->GetAttribute<Rml::String>("data-escape", "close"));
    return true;
}

bool HandleGameAction(pcstr action)
{
    Rml::ElementDocument* doc = top_active_document();
    if (!doc || !action || !*action)
        return false;
    const Rml::String attr = Rml::String("data-on-") + action;
    if (!doc->HasAttribute(attr))
        return false;
    run_document_action(doc, doc->GetAttribute<Rml::String>(attr, "none"));
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// net1438 (UI2b): экраны по описаниям. Реализатор не знает ни одного экрана по имени - только то, что прочитано.
namespace
{
screen::Registry g_screens;
bool g_screens_loaded = false;
xr_vector<shared_str> g_screens_missing; // имена, о которых уже сказано в логе (экран зовут каждый кадр)

const screen::Blueprint* find_screen(pcstr name)
{
    if (!g_screens_loaded)
        ReloadScreens();
    const screen::Blueprint* found = g_screens.find(name);
    if (found || !name)
        return found;
    for (const shared_str& known : g_screens_missing)
        if (0 == xr_strcmp(known.c_str(), name))
            return nullptr;
    g_screens_missing.push_back(name);
    Msg("! [ui] no screen blueprint '%s' in gamedata\\ui\\screens.ltx", name);
    return nullptr;
}
// net1443 (UI2c): может ли документ читать модель (action = false) или слать намерения пространства (true).
// Права - в описании экрана этого документа. Не проверяются: код не из документа и документ без описания
// (открытый по пути командой ui_open - отладочный).
bool game_access(Rml::ElementDocument* doc, const char* name, bool action)
{
    if (!doc || !g_state)
        return true;
    pcstr path = nullptr;
    for (auto& [p, d] : g_state->documents)
        if (d == doc)
            path = p.c_str();
    if (!path)
        path = g_opening_path;
    if (!path)
        return true;
    if (!g_screens_loaded)
        ReloadScreens();
    const screen::Blueprint* blueprint = g_screens.by_document(path);
    if (!blueprint)
        return true;
    if (action ? blueprint->may_send(name) : blueprint->reads(name))
        return true;
    Msg("! [ui] screen '%s' (%s) has no right to %s '%s': add it to '%s' in gamedata\\ui\\screens.ltx",
        blueprint->name.c_str(), path, action ? "send actions" : "read model", name, action ? "actions" : "models");
    return false;
}
} // namespace

void ReloadScreens()
{
    constexpr pcstr file_name = "screens.ltx";
    g_screens.clear();
    g_screens_missing.clear();
    g_screens_loaded = true;
    if (!FS.path_exist(UI_ALIAS) || !FS.exist(UI_ALIAS, file_name))
    {
        Msg("! [ui] no screen blueprints: gamedata\\ui\\%s is missing - screens will not open", file_name);
        return;
    }
    IReader* reader = FS.r_open(UI_ALIAS, file_name);
    if (!reader)
    {
        Msg("! [ui] cannot read gamedata\\ui\\%s", file_name);
        return;
    }
    xr_vector<xr_string> problems;
    u32 count = 0;
    {
        CInifile ini(reader);
        count = g_screens.load(ini, problems);
    }
    FS.r_close(reader);
    for (const xr_string& line : problems)
        Msg("! [ui] %s", line.c_str());
    Msg("* [ui] %u screen blueprint(s), %u rejected", count, u32(problems.size()));
}

bool OpenScreen(pcstr name)
{
    const screen::Blueprint* blueprint = find_screen(name);
    if (!blueprint)
        return false;
    if (IsDocumentOpen(blueprint->document.c_str()))
        return true;
    return ToggleDocument(blueprint->document.c_str());
}

void CloseScreen(pcstr name)
{
    const screen::Blueprint* blueprint = find_screen(name);
    if (blueprint && IsDocumentOpen(blueprint->document.c_str()))
        ToggleDocument(blueprint->document.c_str());
}

bool IsScreenOpen(pcstr name)
{
    const screen::Blueprint* blueprint = find_screen(name);
    return blueprint && IsDocumentOpen(blueprint->document.c_str());
}

void LogScreens()
{
    if (!g_screens_loaded)
        ReloadScreens();
    Msg("* [ui] screens: %u", u32(g_screens.screens().size()));
    for (const screen::Blueprint& blueprint : g_screens.screens())
    {
        xr_string models, actions;
        for (const shared_str& model : blueprint.models)
            models += (models.empty() ? "" : ",") + xr_string(model.c_str());
        for (const shared_str& action : blueprint.actions)
            actions += (actions.empty() ? "" : ",") + xr_string(action.c_str());
        Msg("  %-14s %-8s %-7s %s %s | models: %s | actions: %s", blueprint.name.c_str(), screen::layer_name(blueprint.layer),
            blueprint.passive ? "passive" : "cursor", IsDocumentOpen(blueprint.document.c_str()) ? "[open]" : "[    ]",
            blueprint.document.c_str(), models.empty() ? "-" : models.c_str(), actions.empty() ? "-" : actions.c_str());
    }
    // net1443: сверка описаний с тем, что зарегистрировала игра (опечатка в имени модели, экран под механизм,
    // которого в этой сборке нет)
    std::vector<std::string> model_names, action_names;
    js::game_names(model_names, action_names);
    xr_vector<shared_str> known_models, known_actions;
    for (const std::string& item : model_names)
        known_models.push_back(item.c_str());
    for (const std::string& item : action_names)
        known_actions.push_back(item.c_str());
    xr_vector<xr_string> problems;
    const u32 unknown = g_screens.check(known_models, known_actions, problems);
    for (const xr_string& line : problems)
        Msg("! [ui] %s", line.c_str());
    Msg("* [ui] screens checked against %u model(s) and %u action namespace(s): %u problem(s)", u32(known_models.size()),
        u32(known_actions.size()), unknown);
}

void SetCommandHandler(CommandHandler handler)
{
    if (g_state)
        g_state->commands = handler;
}
} // namespace xray::ui
