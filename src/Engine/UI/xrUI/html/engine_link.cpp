// net990 (U7.0): связь показа xrUICore (RmlUi + QuickJS) с движком - бывший xrEngine/rml_ui.cpp. Движок знает только
// IUserInterface (xrEngine/IUserInterface.h), реализация - здесь; модуль игры ставит g_pUserInterface (xrGameModule).
// net965 (U2, doc/ui_plan.md): новый интерфейс (xrUI: RmlUi + QuickJS) в движке - рендер, кадр, ввод, консоль.
// Рендер RmlUi даёт фабрика рендера (IRmlRender, сейчас рисует только DG); xrUI держит копии сеток и картинок и
// переживает смену рендера. Ввод: пока открыт документ, приёмник ввода (IInputReceiver) стоит наверху стека и всё
// отдаёт RmlUi (приоритеты: консоль/ImGui -> RmlUi -> старый интерфейс -> игра). Курсор - системный (режим UI).
#include "pch.hpp"

#include "Engine/xrEngine/IUserInterface.h"
#include "Engine/xrEngine/xr_input.h"
#include "Engine/xrEngine/IInputReceiver.h"
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h"
#include "Engine/xrEngine/xr_level_controller.h"
#include "Engine/xrEngine/api/render/RenderFactory.h"
#include "Engine/xrEngine/api/render/RmlRender.h"
#include "html_ui.h"

#include "Engine/xrEngine/StringTable/StringTable.h"
#include "Core/xrCore/Text/StringConversion.hpp"

#include <SDL.h>
#include <chrono>
#include <locale>
#include <string>

namespace xray::ui::link
{
void update_input();
namespace
{
IRmlRender* g_render = nullptr;

// ------------------------------------------------------------------ net971 (U5.2): консоль, тексты, клавиши
// net979: уже UTF-8 (имена звуковых устройств от OpenAL и т. п.) - не перекодировать второй раз
bool is_utf8(pcstr s)
{
    bool wide = false;
    for (auto p = reinterpret_cast<const unsigned char*>(s); p && *p;)
    {
        if (*p < 0x80)
        {
            ++p;
            continue;
        }
        const int n = (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0 || *p == 0xC0 || *p == 0xC1)
            return false;
        for (int i = 1; i <= n; ++i)
            if ((p[i] & 0xC0) != 0x80)
                return false;
        p += n + 1;
        wide = true;
    }
    return wide;
}

xr_string utf8(pcstr s)
{
    static const std::locale locale("");
    return s ? (is_utf8(s) ? xr_string(s) : StringToUTF8(s, locale)) : xr_string();
}

void json_escape(std::string& out, pcstr s)
{
    out += '"';
    for (; s && *s; ++s)
    {
        const char c = *s;
        if (c == '"' || c == '\\')
        {
            out += '\\';
            out += c;
        }
        else if (static_cast<unsigned char>(c) < 0x20)
            out += ' ';
        else
            out += c;
    }
    out += '"';
}

// значение строки "ключ" из плоского JSON ({"action":"forward","index":1})
bool json_str(pcstr json, pcstr key, xr_string& out)
{
    string128 pat;
    xr_sprintf(pat, "\"%s\"", key);
    pcstr p = json ? strstr(json, pat) : nullptr;
    if (!p || !(p = strchr(p + xr_strlen(pat), ':')) || !(p = strchr(p, '"')))
        return false;
    pcstr e = strchr(p + 1, '"');
    if (!e)
        return false;
    out.assign(p + 1, e);
    return true;
}
bool json_int(pcstr json, pcstr key, int& out)
{
    string128 pat;
    xr_sprintf(pat, "\"%s\"", key);
    pcstr p = json ? strstr(json, pat) : nullptr;
    if (!p || !(p = strchr(p + xr_strlen(pat), ':')))
        return false;
    out = atoi(p + 1);
    return true;
}

pcstr cvar_get(pcstr name)
{
    IConsole_Command* c = Console ? Console->GetCommand(name) : nullptr;
    if (!c)
        return nullptr;
    static IConsole_Command::TStatus status;
    status[0] = 0;
    c->GetStatus(status);
    static xr_string out;
    out = utf8(status);
    return out.c_str();
}

pcstr cvar_info(pcstr name)
{
    IConsole_Command* c = Console ? Console->GetCommand(name) : nullptr;
    if (!c)
        return nullptr;
    static std::string j;
    j = "{\"type\":";
    if (auto* f = dynamic_cast<CCC_Float*>(c))
    {
        float lo, hi;
        f->GetBounds(lo, hi);
        j += "\"float\",\"min\":" + std::to_string(lo) + ",\"max\":" + std::to_string(hi);
    }
    else if (auto* i = dynamic_cast<CCC_Integer*>(c))
    {
        int lo, hi;
        i->GetBounds(lo, hi);
        j += "\"int\",\"min\":" + std::to_string(lo) + ",\"max\":" + std::to_string(hi);
    }
    else if (auto* t = dynamic_cast<CCC_Token*>(c))
    {
        j += "\"token\",\"tokens\":[";
        bool first = true;
        for (const xr_token* tok = t->GetToken(); tok && tok->name; ++tok)
        {
            if (!first)
                j += ',';
            first = false;
            json_escape(j, utf8(tok->name).c_str());
        }
        j += ']';
    }
    else if (dynamic_cast<CCC_Mask*>(c) || dynamic_cast<CCC_ToggleMask*>(c))
        j += "\"bool\"";
    else if (dynamic_cast<CCC_String*>(c))
        j += "\"string\"";
    else
        j += "\"action\"";
    j += '}';
    return j.c_str();
}

// net994: имена команд консоли с одним из префиксов (через запятую) - JSON-массив
pcstr cvar_list(pcstr prefixes)
{
    static std::string j;
    j = "[";
    if (Console && prefixes)
    {
        xr_vector<xr_string> pre;
        for (pcstr p = prefixes; *p;)
        {
            pcstr e = strchr(p, ',');
            const xr_string one = e ? xr_string(p, e) : xr_string(p);
            if (!one.empty())
                pre.push_back(one);
            if (!e)
                break;
            p = e + 1;
        }
        bool first = true;
        for (const auto& [name, cmd] : Console->Commands)
        {
            if (!cmd || !name) // bEnabled у команды защищённый - выключенных почти нет, их строку покажет и примет консоль
                continue;
            bool ok = false;
            for (const xr_string& p : pre)
                ok = ok || !strncmp(name, p.c_str(), p.size());
            if (!ok)
                continue;
            if (!first)
                j += ',';
            first = false;
            json_escape(j, name);
        }
    }
    j += ']';
    return j.c_str();
}

pcstr translate(pcstr id)
{
    static xr_string out;
    out = utf8(StringTable().translate(id).c_str());
    return out.c_str();
}

// Клавиши: модель "keybinds" и захват следующей клавиши для действия
xr_string g_capture_action;
int g_capture_index = -1;

pcstr build_keybinds()
{
    static std::string j;
    j = "{\"capture\":";
    string256 cap{};
    if (!g_capture_action.empty())
        xr_sprintf(cap, "%s:%d", g_capture_action.c_str(), g_capture_index);
    json_escape(j, cap);
    j += ",\"actions\":[";
    bool first = true;
    for (const game_action* a = actions; a->action_name; ++a)
    {
        if (!first)
            j += ',';
        first = false;
        j += "{\"name\":";
        json_escape(j, a->action_name);
        for (int k = 0; k < 2; ++k)
        {
            const keyboard_key* key = g_key_bindings[a - actions].m_keyboard[k];
            j += k ? ",\"k1\":" : ",\"k0\":";
            json_escape(j, key ? utf8(key->key_local_name.empty() ? key->key_name : key->key_local_name.c_str()).c_str() : "");
        }
        j += '}';
    }
    j += "]}";
    return j.c_str();
}

bool keybinds_action(pcstr action, pcstr args)
{
    xr_string name;
    int index = 0;
    json_str(args, "action", name);
    json_int(args, "index", index);
    index = index ? 1 : 0;
    if (!xr_strcmp(action, "capture"))
    {
        if (!ActionNameToPtr(name.c_str(), true))
            return false;
        g_capture_action = name;
        g_capture_index = index;
    }
    else if (!xr_strcmp(action, "cancel"))
        g_capture_action.clear();
    else if (!xr_strcmp(action, "clear"))
    {
        if (!ActionNameToPtr(name.c_str(), true))
            return false;
        string256 cmd;
        xr_sprintf(cmd, "%s %s", index ? "unbind_sec" : "unbind", name.c_str());
        Console->Execute(cmd);
    }
    else if (!xr_strcmp(action, "defaults"))
        Console->Execute("default_controls");
    else
        return false;
    xray::ui::TouchGameModel("keybinds");
    return true;
}

// Захват: назначить клавишу (код SDL или кнопку мыши) действию. true - клавиша съедена.
bool capture_key(int dik)
{
    if (g_capture_action.empty())
        return false;
    if (dik != SDL_SCANCODE_ESCAPE)
    {
        if (pcstr key = DikToKeyname(dik))
        {
            string256 cmd;
            xr_sprintf(cmd, "%s %s %s", g_capture_index ? "bind_sec" : "bind", g_capture_action.c_str(), key);
            Console->Execute(cmd);
        }
    }
    g_capture_action.clear();
    xray::ui::TouchGameModel("keybinds");
    return true;
}

class Receiver final : public IInputReceiver
{
    bool m_captured{};

    static int button_of(int btn)
    {
        switch (btn)
        {
        case MOUSE_1: return 0;
        case MOUSE_2: return 1;
        case MOUSE_3: return 2;
        default: return -1;
        }
    }

public:
    bool captured() const { return m_captured; }

    // net971: главное меню (CMainMenu) захватывает ввод кадром позже - вернуться наверх стека (кроме консоли)
    void keep_on_top()
    {
        if (!m_captured || !pInput || pInput->CurrentIR() == this || (Console && Console->bVisible))
            return;
        pInput->iRelease(this);
        pInput->iCapture(this);
    }

    void capture()
    {
        if (m_captured || !pInput)
            return;
        m_captured = true;
        pInput->iCapture(this);
        // net968: мышь игры остаётся захваченной (относительной): курсор - свой у RmlUi, по смещениям (как
        // CUICursor старого интерфейса); системный курсор и GrabInput(false) (net967) - не работали в полном экране
        pInput->EnableTextInput();
        xray::ui::CenterCursor();
    }

    void release()
    {
        if (!m_captured || !pInput)
            return;
        m_captured = false;
        pInput->DisableTextInput();
        pInput->iRelease(this);
    }

    void IR_OnMouseMove(int dx, int dy) override { xray::ui::InputMouseDelta(dx, dy); }
    void IR_OnMousePress(int btn) override
    {
        if (capture_key(btn)) // net971: назначение клавиши - кнопка мыши тоже
            return;
        if (const int b = button_of(btn); b >= 0)
            xray::ui::InputMouseButton(b, true);
    }
    void IR_OnMouseRelease(int btn) override
    {
        if (const int b = button_of(btn); b >= 0)
            xray::ui::InputMouseButton(b, false);
    }
    void IR_OnMouseWheel(float, float y) override { xray::ui::InputMouseWheel(y); }
    void IR_OnKeyboardPress(int dik) override
    {
        if (capture_key(dik)) // net971: идёт назначение клавиши - её и берём (Esc - отмена)
            return;
        if (GetBindedAction(dik) == kCONSOLE && Console)
        {
            Console->Show();
            return;
        }
        // net977: клавиша игрового действия, которую документ ждёт (data-on-<действие>: ПДА закрывается своей клавишей)
        // net978: по всем действиям с их контекстом (talk_switch_to_trade - в контексте разговора)
        for (const game_action* a = actions; a->action_name; ++a)
            if (IsBinded(a->id, dik, a->key_context) && xray::ui::HandleGameAction(a->action_name))
            {
                update_input();
                return;
            }
        if (dik == SDL_SCANCODE_ESCAPE)
        {
            xray::ui::HandleEscape(); // net971: решает верхний документ (data-escape), по умолчанию - закрыть
            update_input();
            return;
        }
        xray::ui::InputKey(dik, true);
        // net1001: повтор при удержании (Backspace, Delete, стрелки) - движок шлёт нажатие один раз, дальше Hold
        m_rep_key = repeatable(dik) ? dik : -1;
        m_rep_next = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
    }
    void IR_OnKeyboardHold(int dik) override
    {
        if (dik != m_rep_key)
            return;
        const auto now = std::chrono::steady_clock::now();
        if (now < m_rep_next)
            return;
        m_rep_next = now + std::chrono::milliseconds(35);
        xray::ui::InputKey(dik, true);
    }
    void IR_OnKeyboardRelease(int dik) override
    {
        if (dik == m_rep_key)
            m_rep_key = -1;
        xray::ui::InputKey(dik, false);
    }
    static bool repeatable(int dik)
    {
        switch (dik)
        {
        case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_DELETE: case SDL_SCANCODE_LEFT: case SDL_SCANCODE_RIGHT:
        case SDL_SCANCODE_UP: case SDL_SCANCODE_DOWN: case SDL_SCANCODE_PAGEUP: case SDL_SCANCODE_PAGEDOWN: return true;
        default: return false;
        }
    }
    int m_rep_key = -1;
    std::chrono::steady_clock::time_point m_rep_next{};
    void IR_OnTextInput(pcstr text) override { xray::ui::InputText(text); }
} g_receiver;

void execute(pcstr command)
{
    if (Console && command && *command)
        Console->Execute(command);
}

class CCC_UiOpen : public IConsole_Command
{
public:
    CCC_UiOpen(pcstr N) : IConsole_Command(N) {}
    void Execute(pcstr args) override
    {
        xray::ui::ToggleDocument(args);
        update_input();
    }
    void Info(TInfo& I) override { xr_strcpy(I, "path from gamedata\\ui, e.g. test/test.rml"); }
};

class CCC_UiTest : public IConsole_Command
{
public:
    CCC_UiTest(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        const bool open = xray::ui::ToggleDocument("test/test.rml");
        update_input();
        if (open && Console)
            Console->Hide();
    }
};

class CCC_UiReload : public IConsole_Command
{
public:
    CCC_UiReload(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override { xray::ui::Reload(); }
};

// net1438 (UI2b): перечень экранов из gamedata\ui\screens.ltx
class CCC_UiScreens : public IConsole_Command
{
public:
    CCC_UiScreens(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override { xray::ui::LogScreens(); }
};

// net1439: открыть и закрыть экран по имени из описаний - для стенда (stand_ui.bat) и отладки
class CCC_UiScreen : public IConsole_Command
{
public:
    CCC_UiScreen(pcstr N) : IConsole_Command(N) {}
    void Execute(pcstr args) override
    {
        const bool open = xray::ui::OpenScreen(args);
        Msg("%s [ui] screen '%s': %s", open ? "*" : "!", args, open ? "open" : "not opened");
        update_input();
    }
    void Info(TInfo& I) override { xr_strcpy(I, "screen name from gamedata\\ui\\screens.ltx, e.g. inventory"); }
};

class CCC_UiScreenClose : public IConsole_Command
{
public:
    CCC_UiScreenClose(pcstr N) : IConsole_Command(N) {}
    void Execute(pcstr args) override
    {
        xray::ui::CloseScreen(args);
        update_input();
    }
    void Info(TInfo& I) override { xr_strcpy(I, "screen name from gamedata\\ui\\screens.ltx"); }
};

class CCC_UiDebugger : public IConsole_Command
{
public:
    CCC_UiDebugger(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        xray::ui::ToggleDebugger();
        update_input();
    }
};

class CCC_UiClose : public IConsole_Command
{
public:
    CCC_UiClose(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        xray::ui::CloseAll();
        update_input();
    }
};
} // namespace

void update_input()
{
    if (xray::ui::WantsInput())
        g_receiver.capture();
    else
        g_receiver.release();
}

void device_create()
{
    if (!xray::ui::IsActive() || g_render || !GEnv.RenderFactory)
        return;
    g_render = GEnv.RenderFactory->CreateRmlRender();
    xray::ui::SetRender(g_render);
    xray::ui::SetCommandHandler(execute);
    xray::ui::SetCvarHandlers(cvar_get, cvar_info); // net971
    xray::ui::SetCvarList(cvar_list); // net994
    xray::ui::SetTranslator(translate);
    xray::ui::RegisterGameModel("keybinds", build_keybinds);
    xray::ui::RegisterGameActions("keybinds", keybinds_action);
    if (g_render && !g_render->Available())
        Msg("~ [ui] renderer does not draw the new UI (RmlUi) - only DG does");
}

void device_destroy()
{
    if (!g_render)
        return;
    xray::ui::SetRender(nullptr); // xrUI отпускает у рендера все сетки и картинки
    GEnv.RenderFactory->DestroyRmlRender(g_render);
    g_render = nullptr;
}

void frame(int width, int height)
{
    if (!g_render)
        return;
    xray::ui::Frame(width, height);
    // документ открылся/закрылся сам (из JS, меню игры, onclick="close")
    if (xray::ui::WantsInput())
    {
        if (!g_receiver.captured())
            g_receiver.capture();
        g_receiver.keep_on_top();
    }
    else if (g_receiver.captured())
        g_receiver.release();
}

void register_commands()
{
    CMD1(CCC_UiTest, "ui_test");
    CMD1(CCC_UiOpen, "ui_open");
    CMD1(CCC_UiClose, "ui_close");
    CMD1(CCC_UiReload, "ui_reload");
    CMD1(CCC_UiScreens, "ui_screens");
    CMD1(CCC_UiScreen, "ui_screen");
    CMD1(CCC_UiScreenClose, "ui_screen_close");
    CMD1(CCC_UiDebugger, "ui_debugger");
}
} // namespace xray::ui::link

// net990: реализация для движка
namespace
{
class EngineLinkImpl final : public IUserInterface
{
public:
    bool Initialize() override { return xray::ui::Initialize(); }
    void Shutdown() override { xray::ui::Shutdown(); }
    void RegisterCommands() override { xray::ui::link::register_commands(); }
    void OnDeviceCreate() override { xray::ui::link::device_create(); }
    void OnDeviceDestroy() override { xray::ui::link::device_destroy(); }
    void OnFrame(int width, int height) override { xray::ui::link::frame(width, height); }
} g_engine_link;
} // namespace

IUserInterface* xray::ui::EngineLink() { return &g_engine_link; }
