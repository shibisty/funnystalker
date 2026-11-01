#include "stdafx.h"
#include <initializer_list>
#include "IGame_Level.h"

#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"
#include "EngineAPI.h"
#include "RenderDocCapture.h" // net332
#include "xrCore/Threading/FlightRecorder.h" // net765

#include "CameraManager.h"
#include "Environment.h"
#include "xr_input.h"
#include "CustomHUD.h"

#include "xr_object.h"
#include "xr_object_list.h"
#include "xrResources/Resources.h" // net911 (RS1): res_dump

xr_vector<xr_token> VidQualityToken;

extern xr_vector<xr_token> vid_monitor_token;
extern xr_map<u32, xr_vector<xr_token>> vid_mode_token;

const xr_token vid_bpp_token[] = {{"16", 16}, {"32", 32}, {0, 0}};
// net198: бэкенд звука (Sound.h)
// net626: OpenAL убран - «openal» из старых user.ltx принимается и открывает miniaudio
const xr_token snd_backend_token[] = {{"miniaudio", snd_backend_miniaudio}, {"null", snd_backend_null}, // net201
    {"openal", snd_backend_openal}, {0, 0}};

void IConsole_Command::InvalidSyntax()
{
    TInfo I;
    Info(I);
    Msg("~ Invalid syntax in call to '%s'", cName);
    Msg("~ Valid arguments: %s", I);
}

//-----------------------------------------------------------------------

void IConsole_Command::add_to_LRU(shared_str const& arg)
{
    if (arg.size() == 0 || bEmptyArgsHandled)
    {
        return;
    }

    bool dup = (std::find(m_LRU.begin(), m_LRU.end(), arg) != m_LRU.end());
    if (!dup)
    {
        m_LRU.push_back(arg);
        if (m_LRU.size() > LRU_MAX_COUNT)
        {
            m_LRU.erase(m_LRU.begin());
        }
    }
}

void IConsole_Command::add_LRU_to_tips(vecTips& tips)
{
    vecLRU::reverse_iterator it_rb = m_LRU.rbegin();
    vecLRU::reverse_iterator it_re = m_LRU.rend();
    for (; it_rb != it_re; ++it_rb)
    {
        tips.push_back((*it_rb));
    }
}

// =======================================================

class CCC_Quit : public IConsole_Command
{
public:
    CCC_Quit(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        // TerminateProcess(GetCurrentProcess(),0);
        Console->Hide();
        Engine.Event.Defer("KERNEL:disconnect");
        Engine.Event.Defer("KERNEL:quit");
    }
};
//-----------------------------------------------------------------------
// net428 (RT3, doc/render_plan.md): frame_hold - следующий кадр повтором: время стоит, логика мира не идёт,
// рендер рисует тот же мир ещё раз (сравнение картинки двух путей рендера без «шума» сцены; r__step_pair)
// net765 (E3): flight_dump [N] - последние N (по умолчанию 100) событий самописца всех потоков - в лог
// net911 (RS1, doc/resources_plan.md): сводка реестра ресурсов в лог
class CCC_ResDump : public IConsole_Command
{
public:
    CCC_ResDump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        int n = args && *args ? atoi(args) : 20;
        clamp(n, 0, 500);
        xray::resources::dump(unsigned(n));
    }
    void Info(TInfo& I) override { xr_strcpy(I, "[top=20] resources registry: per kind and slowest in-frame loads"); }
};

class CCC_FlightDump : public IConsole_Command
{
public:
    CCC_FlightDump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        int n = args && *args ? atoi(args) : 100;
        clamp(n, 1, 2000);
        xray::flight::DumpToLog(size_t(n));
    }
    void Info(TInfo& I) override { xr_strcpy(I, "[events=100] flight recorder of all threads to the log"); }
};

void cam_lock_command(pcstr args); // CameraManager.cpp, net779
class CCC_CamLock : public IConsole_Command
{
public:
    CCC_CamLock(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override { cam_lock_command(args); }
    void Info(TInfo& I) override { xr_strcpy(I, "save|load|off - fixed camera for r__step comparisons"); }
};

class CCC_FrameHold : public IConsole_Command
{
public:
    CCC_FrameHold(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr /*args*/) override { Device.HoldNextFrame(); }
};
//-----------------------------------------------------------------------
class CCC_DbgStrCheck : public IConsole_Command
{
public:
    CCC_DbgStrCheck(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { g_pStringContainer->verify(); }
};

class CCC_DbgStrDump : public IConsole_Command
{
public:
    CCC_DbgStrDump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { g_pStringContainer->dump(); }
};
//-----------------------------------------------------------------------
class CCC_E_Dump : public IConsole_Command
{
public:
    CCC_E_Dump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { Engine.Event.Dump(); }
};
class CCC_E_Signal : public IConsole_Command
{
public:
    CCC_E_Signal(pcstr N) : IConsole_Command(N){};
    virtual void Execute(pcstr args)
    {
        char Event[128], Param[128];
        Event[0] = 0;
        Param[0] = 0;
        sscanf(args, "%[^,],%s", Event, Param);
        Engine.Event.Signal(Event, (u64)Param);
    }
};

//-----------------------------------------------------------------------
class CCC_Help : public IConsole_Command
{
public:
    CCC_Help(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        Log("- --- Command listing: start ---");
        for (const auto [name, command] : Console->Commands)
        {
            IConsole_Command& C = *command;
            TStatus status;
            C.GetStatus(status);
            TInfo info;
            C.Info(info);

            Msg("%-20s (%-10s) --- %s", C.Name(), status, info);
        }
        Log("Key: Ctrl + A         === Select all ");
        Log("Key: Ctrl + C         === Copy to clipboard ");
        Log("Key: Ctrl + V         === Paste from clipboard ");
        Log("Key: Ctrl + X         === Cut to clipboard ");
        Log("Key: Ctrl + Z         === Undo ");
        Log("Key: Ctrl + Insert    === Copy to clipboard ");
        Log("Key: Shift + Insert   === Paste from clipboard ");
        Log("Key: Shift + Delete   === Cut to clipboard ");
        Log("Key: Insert           === Toggle mode <Insert> ");
        Log("Key: Back / Delete          === Delete symbol left / right ");

        Log("Key: Up   / Down            === Prev / Next command in tips list ");
        Log("Key: Ctrl + Up / Ctrl + Down === Prev / Next executing command ");
        Log("Key: Left, Right, Home, End {+Shift/+Ctrl}       === Navigation in text ");
        Log("Key: PageUp / PageDown      === Scrolling history ");
        Log("Key: Tab  / Shift + Tab     === Next / Prev possible command from list");
        Log("Key: Enter  / NumEnter      === Execute current command ");

        Log("- --- Command listing: end ----");
    }
};

XRCORE_API void _dump_open_files(int mode);
class CCC_DumpOpenFiles : public IConsole_Command
{
public:
    CCC_DumpOpenFiles(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = false; };
    virtual void Execute(pcstr args)
    {
        int _mode = atoi(args);
        _dump_open_files(_mode);
    }
};

//-----------------------------------------------------------------------
class CCC_SaveCFG : public IConsole_Command
{
public:
    CCC_SaveCFG(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        string_path cfg_full_name;
        xr_strcpy(cfg_full_name, (xr_strlen(args) > 0) ? args : Console->ConfigFile);

        const bool own_file = xr_strlen(args) == 0; // net1086: основной файл настроек (user.ltx)
        if (own_file)
            Console->SyncCfgFromDisk(); // правка файла рукой не затирается: сначала применить, затем сохранить

        bool b_abs_name = xr_strlen(cfg_full_name) > 2 && cfg_full_name[1] == ':';

        if (!b_abs_name)
            FS.update_path(cfg_full_name, "$app_data_root$", cfg_full_name);

        if (strext(cfg_full_name))
            *strext(cfg_full_name) = 0;
        xr_strcat(cfg_full_name, ".ltx");

        bool b_allow = true;
#if defined(XR_PLATFORM_WINDOWS)
        if (FS.exist(cfg_full_name))
            b_allow = SetFileAttributes(cfg_full_name, FILE_ATTRIBUTE_NORMAL);
#endif
        if (b_allow)
        {
            // net384: сначала в память, затем во временный файл рядом и подмена одним переименованием.
            // Раньше FS.w_open обрезал файл до нуля и писал прямо в него: при полном диске fwrite падал
            // в R_ASSERT (вылет на выходе, 30.09), а user.ltx оставался пустым - все настройки терялись.
            // Теперь при любой ошибке записи прежний файл цел, игра не падает.
            CMemoryWriter mem;
            for (const auto [name, command] : Console->Commands)
                command->Save(&mem);
            // net629: настройки DG, которых нет у этого рендера, - как были в файле
            for (const auto& [name, line] : Console->UnknownCfgLines)
                if (Console->Commands.find(name.c_str()) == Console->Commands.end())
                    mem.w_string(line.c_str());

            string_path tmp_name;
            strconcat(tmp_name, cfg_full_name, ".tmp");
            VerifyPath(tmp_name);

            pcstr failed = nullptr;
            int err = 0;
            if (FILE* f = fopen(tmp_name, "wb"))
            {
                if (mem.size() && fwrite(mem.pointer(), mem.size(), 1, f) != 1)
                    failed = "write", err = errno;
                if (!failed && fflush(f) != 0)
                    failed = "flush", err = errno;
                if (fclose(f) != 0 && !failed)
                    failed = "close", err = errno;
            }
            else
                failed = "create", err = errno;

            if (!failed)
            {
#if defined(XR_PLATFORM_WINDOWS)
                if (!MoveFileExA(tmp_name, cfg_full_name, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                    failed = "replace", err = int(GetLastError());
#else
                if (rename(tmp_name, cfg_full_name) != 0)
                    failed = "replace", err = errno;
#endif
            }

            if (!failed)
            {
                if (own_file)
                    Console->CfgSnapshot.assign(reinterpret_cast<const char*>(mem.pointer()), mem.size()); // net1086
                Msg("Config-file [%s] saved successfully", cfg_full_name);
            }
            else
            {
                string1024 error{};
                if (xr_strcmp(failed, "replace") != 0)
                    xr_strerror(err, error, sizeof(error));
                Msg("! Cannot store config file [%s]: %s failed (%d %s) - the previous file is kept",
                    cfg_full_name, failed, err, error);
                remove(tmp_name);
            }
        }
        else
            Msg("! Cannot store config file [%s]", cfg_full_name);
    }
};
CCC_LoadCFG::CCC_LoadCFG(pcstr N) : IConsole_Command(N){};

void CCC_LoadCFG::Execute(pcstr args)
{
    Msg("Executing config-script \"%s\"...", args);
    string_path cfg_name;

    xr_strcpy(cfg_name, args);
    if (strext(cfg_name))
        *strext(cfg_name) = 0;
    xr_strcat(cfg_name, ".ltx");

    string_path cfg_full_name;

    FS.update_path(cfg_full_name, "$app_data_root$", cfg_name);

    if (!FS.exist(cfg_full_name))
        FS.update_path(cfg_full_name, "$fs_root$", cfg_name);

    if (!FS.exist(cfg_full_name))
        xr_strcpy(cfg_full_name, cfg_name);

    IReader* F = FS.r_open(cfg_full_name);

    string1024 str;
    if (F != nullptr)
    {
        ++Console->CfgDepth;
        while (!F->eof())
        {
            F->r_string(str, sizeof(str));
            if (allow(str))
                Console->Execute(str);
        }
        --Console->CfgDepth;
        FS.r_close(F);
        Msg("[%s] successfully loaded.", cfg_full_name);
    }
    else
    {
        Msg("! Cannot open script file [%s]", cfg_full_name);
    }
}

CCC_LoadCFG_custom::CCC_LoadCFG_custom(pcstr cmd) : CCC_LoadCFG(cmd) { xr_strcpy(m_cmd, cmd); };
bool CCC_LoadCFG_custom::allow(pcstr cmd) { return (cmd == strstr(cmd, m_cmd)); };
//-----------------------------------------------------------------------
class CCC_Start : public IConsole_Command
{
    void parse(pstr dest, pcstr args, pcstr name)
    {
        dest[0] = 0;
        if (strstr(args, name))
            sscanf(strstr(args, name) + xr_strlen(name), "(%[^)])", dest);
    }

    // net1075: в нижний регистр - всё, кроме значений name=, pass=, psw=, sdkpsw= (имя и пароли чувствительны
    // к регистру). Ключ ищется только после начала строки или '/', чтобы psw= не нашёлся внутри sdkpsw=.
    static void protect_values_strlwr(pstr str, std::initializer_list<pcstr> keys)
    {
        string4096 orig;
        xr_strcpy(orig, sizeof(orig), str);
        xr_strlwr(str);
        const size_t len = xr_strlen(str);
        for (pcstr key : keys)
        {
            const size_t klen = xr_strlen(key);
            for (size_t pos = 0; pos + klen <= len; ++pos)
            {
                if ((pos != 0 && str[pos - 1] != '/') || strncmp(str + pos, key, klen) != 0)
                    continue;
                size_t end = pos + klen;
                while (end < len && str[end] != '/')
                    ++end;
                for (size_t k = pos + klen; k < end; ++k)
                    str[k] = orig[k];
            }
        }
    }

public:
    CCC_Start(pcstr N) : IConsole_Command(N) { bLowerCaseArgs = false; };
    virtual void Execute(pcstr args)
    {
        /* if (g_pGameLevel) {
         Log ("! Please disconnect/unload first");
         return;
         }
         */
        string4096 op_server, op_client;
        op_server[0] = 0;
        op_client[0] = 0;

        parse(op_server, args, "server"); // 1. server
        parse(op_client, args, "client"); // 2. client

        protect_values_strlwr(op_server, {"psw=", "sdkpsw="});
        protect_values_strlwr(op_client, {"name=", "pass=", "psw=", "sdkpsw="});

        if (!op_client[0] && strstr(op_server, "single"))
            xr_strcpy(op_client, "localhost");

        if (0 == xr_strlen(op_client))
        {
            Log("! Can't start game without client. Arguments: '%s'.", args);
            return;
        }
        if (g_pGameLevel)
            Engine.Event.Defer("KERNEL:disconnect");

        Engine.Event.Defer(
            "KERNEL:start", u64(xr_strlen(op_server) ? xr_strdup(op_server) : 0), u64(xr_strdup(op_client)));
    }
};

class CCC_Disconnect : public IConsole_Command
{
public:
    CCC_Disconnect(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { Engine.Event.Defer("KERNEL:disconnect"); }
};
//-----------------------------------------------------------------------
class CCC_VID_Reset : public IConsole_Command
{
public:
    CCC_VID_Reset(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        if (Device.b_is_Ready)
        {
            Device.Reset();
        }
    }
};
//-----------------------------------------------------------------------
class CCC_VidMonitor : public CCC_Token
{
public:
    CCC_VidMonitor(pcstr name) : CCC_Token(name, &psDeviceMode.Monitor, nullptr) {}

    const xr_token* GetToken() noexcept override
    {
        return vid_monitor_token.data();
    }
};
//-----------------------------------------------------------------------
class CCC_VidMode : public CCC_Token
{
    u32 _dummy = 0;

public:
    CCC_VidMode(pcstr name) : CCC_Token(name, &_dummy, nullptr) {}

    void Execute(pcstr args) override
    {
        u32 w, h, r = 0;
        const int cnt = sscanf(args, "%ux%u (%uHz)", &w, &h, &r);
        if (cnt >= 2)
        {
            psDeviceMode.Width = w;
            psDeviceMode.Height = h;

            if (cnt == 3)
            {
                psDeviceMode.RefreshRate = r;
                m_Refresh60hz.set(fl_Refresh60hz, psDeviceMode.RefreshRate == 60);
            }
        }
        else
        {
            Msg("! Wrong video mode [%s]", args);
        }
    }

    const xr_token* GetToken() noexcept override
    {
        return vid_mode_token[psDeviceMode.Monitor].data();
    }

    void GetStatus(TStatus& S) override
    {
        xr_sprintf(S, "%ux%u (%uHz)", psDeviceMode.Width, psDeviceMode.Height, psDeviceMode.RefreshRate);
    }

    void Info(TInfo& I) override
    {
        xr_strcpy(I, sizeof(I), "change screen resolution WxH (RHz)");
    }

    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        TStatus buf;
        xr_sprintf(buf, "%ux%u (%dHz) (current)", psDeviceMode.Width, psDeviceMode.Height, psDeviceMode.RefreshRate);
        tips.push_back(buf);

        const xr_token* tok = GetToken();
        while (tok->name)
        {
            tips.push_back(tok->name);
            tok++;
        }
    }

private:
    enum { fl_Refresh60hz = 1u << 0u };
    inline static Flags32 m_Refresh60hz; // for rs_refresh_60hz backwards compatibility

public:
    class CCC_Refresh60hz final : public CCC_Mask
    {
    public:
        CCC_Refresh60hz(pcstr name) : CCC_Mask(name, &m_Refresh60hz, fl_Refresh60hz)
        {
            m_Refresh60hz.set(fl_Refresh60hz, psDeviceMode.RefreshRate == 60);
        }

        void Execute(pcstr args) override
        {
            CCC_Mask::Execute(args);
            if (GetValue())
                psDeviceMode.RefreshRate = 60;
            else
                psDeviceMode.RefreshRate = 0; // Device will adjust
        }
    };
};
using CCC_Refresh60hz = CCC_VidMode::CCC_Refresh60hz;
//-----------------------------------------------------------------------
class CCC_VidWindowMode final : public CCC_Token
{
    inline static xr_token vid_window_mode_token[] =
    {
        { "st_opt_windowed",                rsWindowed             },
        { "st_opt_windowed_borderless",     rsWindowedBorderless   },
        { "st_opt_fullscreen",              rsFullscreen           },
        { "st_opt_fullscreen_borderless",   rsFullscreenBorderless },
        { nullptr,                          -1                     },
    };

public:
    CCC_VidWindowMode(pcstr name) : CCC_Token(name, &psDeviceMode.WindowStyle, vid_window_mode_token) {}

    void Execute(pcstr args) override
    {
        CCC_Token::Execute(args);
        m_fullscreen.set(fl_fullscreen, psDeviceMode.WindowStyle == rsFullscreen);
    }

private:
    enum { fl_fullscreen = 1u << 0u };
    inline static Flags32 m_fullscreen; // for rs_fullscreen backwards compatibility

public:
    class CCC_Fullscreen final : public CCC_Mask
    {
    public:
        CCC_Fullscreen(pcstr name) : CCC_Mask(name, &m_fullscreen, fl_fullscreen)
        {
            m_fullscreen.set(fl_fullscreen, psDeviceMode.WindowStyle == rsFullscreen);
        }

        void Execute(pcstr args) override
        {
            CCC_Mask::Execute(args);
            if (GetValue())
                psDeviceMode.WindowStyle = rsFullscreen;
            else
                psDeviceMode.WindowStyle = rsWindowedBorderless;
        }
    };
};
using CCC_Fullscreen = CCC_VidWindowMode::CCC_Fullscreen;
//-----------------------------------------------------------------------
// net203b (S5): принудительная среда слушателя - проверить реверб на слух.
class CCC_SND_EnvForce : public IConsole_Command
{
public:
    CCC_SND_EnvForce(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override { sound_env_force(args); }
    void Info(TInfo& I) override { xr_strcpy(I, "environment preset name (room, plant, bathroom...) or off"); }
};

class CCC_SND_Restart : public IConsole_Command
{
public:
    CCC_SND_Restart(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        // net201 (S4): пересоздать устройство и голоса бэкенда snd_backend -
        // на загруженном уровне тоже, звуки продолжаются.
        Engine.Sound.Restart();
    }
};

//-----------------------------------------------------------------------
float ps_gamma = 1.f, ps_brightness = 1.f, ps_contrast = 1.f;
class CCC_Gamma : public CCC_Float
{
public:
    CCC_Gamma(pcstr N, float* V) : CCC_Float(N, V, 0.5f, 1.5f) {}
    virtual void Execute(pcstr args)
    {
        CCC_Float::Execute(args);
        GEnv.Render->setGamma(ps_gamma);
        GEnv.Render->setBrightness(ps_brightness);
        GEnv.Render->setContrast(ps_contrast);
        GEnv.Render->updateGamma();
    }
};

//-----------------------------------------------------------------------
/*
#ifdef DEBUG
extern int g_bDR_LM_UsePointsBBox;
extern int g_bDR_LM_4Steps;
extern int g_iDR_LM_Step;
extern Fvector g_DR_LM_Min, g_DR_LM_Max;

class CCC_DR_ClearPoint : public IConsole_Command
{
public:
CCC_DR_ClearPoint(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
virtual void Execute(pcstr args) {
g_DR_LM_Min.x = 1000000.0f;
g_DR_LM_Min.z = 1000000.0f;

g_DR_LM_Max.x = -1000000.0f;
g_DR_LM_Max.z = -1000000.0f;

Msg("Local BBox (%f, %f) - (%f, %f)", g_DR_LM_Min.x, g_DR_LM_Min.z, g_DR_LM_Max.x, g_DR_LM_Max.z);
}
};

class CCC_DR_TakePoint : public IConsole_Command
{
public:
CCC_DR_TakePoint(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
virtual void Execute(pcstr args) {
Fvector CamPos = Device.vCameraPosition;

if (g_DR_LM_Min.x > CamPos.x) g_DR_LM_Min.x = CamPos.x;
if (g_DR_LM_Min.z > CamPos.z) g_DR_LM_Min.z = CamPos.z;

if (g_DR_LM_Max.x < CamPos.x) g_DR_LM_Max.x = CamPos.x;
if (g_DR_LM_Max.z < CamPos.z) g_DR_LM_Max.z = CamPos.z;

Msg("Local BBox (%f, %f) - (%f, %f)", g_DR_LM_Min.x, g_DR_LM_Min.z, g_DR_LM_Max.x, g_DR_LM_Max.z);
}
};

class CCC_DR_UsePoints : public CCC_Integer
{
public:
CCC_DR_UsePoints(pcstr N, int* V, int _min=0, int _max=999) : CCC_Integer(N, V, _min, _max) {};
virtual void Save (IWriter *F) {};
};
#endif
*/

ENGINE_API bool renderer_allow_override = false;
ENGINE_API bool renderer_switch_applying = false;

class CCC_renderer : public CCC_Token
{
    typedef CCC_Token inherited;

    u32 renderer_value = 0;
    static bool cmd_lock;

public:
    CCC_renderer(pcstr N) : inherited(N, &renderer_value, NULL) {};
    ~CCC_renderer() override {}
    void Execute(pcstr args) override
    {
        if ((renderer_allow_override == false) && (cmd_lock == true))
        {
            /*
             * It is a case when the renderer type was specified as
             * an application command line argument. This setting should
             * have the highest priority over other command invocations
             * (e.g. user config loading).
             */
            Msg("Renderer is overrided by command line argument");
            return;
        }

        // Значение до записи: своп нужен только если режим действительно
        // сменился. Иначе загрузка user.ltx на старте, где эта команда
        // выполняется первый раз, заказывала бы своп сама на себя.
        const u32 previous = renderer_value;

        inherited::Execute(args);

        cmd_lock = true;

        // Единая точка. Список рендеров в игровом меню
        // (ui_mm_opt: options_item entry="renderer") и панель настроек SDK
        // пишут ровно эту переменную - и обе теперь меняют рендер на лету,
        // без отдельной команды и без перезапуска. Пометка depend="restart"
        // в разметке меню осталась от прежнего поведения и больше не
        // соответствует действительности.
        //
        // GEnv.Render == nullptr - это старт: конфиг читается ДО того, как
        // рендер выбран (CEngineAPI::Initialize берёт значение уже отсюда),
        // и свопать там нечего.
        if (GEnv.Render && !renderer_switch_applying && renderer_value != previous)
        {
            // Имя режима спрашиваем у самой команды, а не ищем по значению:
            // в VidQualityToken id - это номер режима внутри модуля рендера, а
            // не порядок в списке, и собственный поиск по нему легко разошёлся
            // бы с тем, что читает CEngineAPI::SelectRenderer.
            TStatus current;
            GetStatus(current);
            Engine.External.RequestRendererSwitch(current);
        }
    }

    void Save(IWriter* F) override
    {
        if (renderer_allow_override == false)
        {   // Do not save forced value
            return;
        }

        tokens = VidQualityToken.data();
        inherited::Save(F);
    }

    const xr_token* GetToken() noexcept override
    {
        tokens = VidQualityToken.data();
        return inherited::GetToken();
    }
};
bool CCC_renderer::cmd_lock = false;

// Runtime renderer switch (hot-swap). Queues a request that CEngineAPI applies
// at the next frame boundary. Works with a level loaded: the game-side holders
// (CRendererSwitchHolder) release and re-materialise everything that belongs to
// the dying renderer, and the level is re-loaded into the new one in place.
//
// The 'force' word from the measuring days is accepted and ignored, so that
// notes and scripts written back then keep working.
class CCC_RendererSwitch : public IConsole_Command
{
    typedef IConsole_Command inherited;
public:
    CCC_RendererSwitch(pcstr N) : inherited(N) { bEmptyArgsHandled = false; }

    void Execute(pcstr args) override
    {
        if (!args || !args[0])
        {
            InvalidSyntax();
            return;
        }

        string256 mode;
        xr_strcpy(mode, args);

        if (char* space = strchr(mode, ' '))
            *space = 0; // прежнее слово 'force' принимаем и игнорируем

        Engine.External.RequestRendererSwitch(mode);
        Msg("~ renderer_switch: queued [%s]", mode);
    }

    void Info(TInfo& I) override
    {
        xr_strcpy(I, "switch renderer at runtime, e.g. 'renderer_switch renderer_r2'");
    }

    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        for (const auto& tok : VidQualityToken)
            if (tok.name)
                tips.emplace_back(tok.name);
    }
};

class CCC_soundDevice : public CCC_Token
{
    typedef CCC_Token inherited;

public:
    CCC_soundDevice(pcstr N) : inherited(N, &snd_device_id, NULL){};
    virtual ~CCC_soundDevice() {}
    virtual void Execute(pcstr args)
    {
        GetToken();
        if (!tokens)
            return;
        inherited::Execute(args);
    }

    void GetStatus(TStatus& S) override
    {
        GetToken();
        if (!tokens)
            return;
        inherited::GetStatus(S);
    }

    const xr_token* GetToken() noexcept override
    {
        tokens = Engine.Sound.GetDevicesList().data();
        return tokens;
    }

    virtual void Save(IWriter* F)
    {
        GetToken();
        if (!tokens)
            return;
        inherited::Save(F);
    }
};

//-----------------------------------------------------------------------

class CCC_ExclusiveMode : public IConsole_Command
{
private:
    typedef IConsole_Command inherited;

public:
    CCC_ExclusiveMode(pcstr N) : inherited(N) {}
    virtual void Execute(pcstr args)
    {
        bool value = false;
        if (!xr_strcmp(args, "on"))
            value = true;
        else if (!xr_strcmp(args, "off"))
            value = false;
        else if (!xr_strcmp(args, "true"))
            value = true;
        else if (!xr_strcmp(args, "false"))
            value = false;
        else if (!xr_strcmp(args, "1"))
            value = true;
        else if (!xr_strcmp(args, "0"))
            value = false;
        else
            InvalidSyntax();

        pInput->ExclusiveMode(value);
    }

    virtual void Save(IWriter* F) {}
};

class ENGINE_API CCC_HideConsole : public IConsole_Command
{
public:
    CCC_HideConsole(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(pcstr args) { Console->Hide(); }
    void GetStatus(TStatus& S) override { S[0] = 0; }
    virtual void Info(TInfo& I) { xr_sprintf(I, sizeof(I), "hide console"); }
};

class CCC_Editor : public IConsole_Command
{
public:
    CCC_Editor(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        Device.editor().SetState(xray::editor::ide::visible_state::full);
    }
};

ENGINE_API float g_fov = 67.5f;
ENGINE_API float psHUD_FOV = 0.45f;

// extern int psSkeletonUpdate;
extern int rsDVB_Size;
extern int rsDIB_Size;

extern int psNET_DedicatedSleep;

extern Flags32 psEnvFlags;
// extern float r__dtex_range;

extern int g_ErrorLineCount;

ENGINE_API int ps_r__Supersample = 1;
ENGINE_API int ps_r__WallmarksOnSkeleton = 0;
ENGINE_API shared_str current_player_hud_sect{};

extern int ps_fps_limit;
extern int psSdkTrace;
extern int ps_fps_limit_in_menu;

#ifdef DEBUG
class CCC_SunshaftsIntensity : public CCC_Float
{
public:
    CCC_SunshaftsIntensity(pcstr N, float* V, float _min, float _max) : CCC_Float(N, V, _min, _max) {}
    void Save(IWriter*) override {}
};
#endif

class CCC_StatDump : public IConsole_Command
{
public:
    CCC_StatDump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override
    {
        u32 frames = 120;
        if (args && args[0])
            sscanf(args, "%u", &frames);
        clamp(frames, u32(1), u32(2000));
        if (Device.Statistics())
            Device.Statistics()->RequestDump(frames);
    }

    void Info(TInfo& I) override { xr_strcpy(I, "dump per-frame statistics to the log for N frames (default 120)"); }
};

// net332 (B1): RenderDoc внутри движка, см. RenderDocCapture.h
class CCC_RdocCapture : public IConsole_Command
{
public:
    CCC_RdocCapture(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override
    {
        u32 frames = 1;
        if (args && args[0])
            sscanf(args, "%u", &frames);
        rdoc::Capture(frames);
    }

    void Info(TInfo& I) override { xr_strcpy(I, "RenderDoc: capture the next N frames (default 1, max 60)"); }
};

class CCC_RdocUI : public IConsole_Command
{
public:
    CCC_RdocUI(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override { rdoc::LaunchUI(); }
    void Info(TInfo& I) override { xr_strcpy(I, "RenderDoc: open the replay UI with the last capture"); }
};

class CCC_RdocStatus : public IConsole_Command
{
public:
    CCC_RdocStatus(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override { rdoc::Status(); }
    void Info(TInfo& I) override { xr_strcpy(I, "RenderDoc: attach state, capture count and folder"); }
};

// Не сохраняется в user.ltx: включается на сеанс отладки
class CCC_RdocOnSwitch : public CCC_Integer
{
public:
    CCC_RdocOnSwitch(pcstr N, int* V, int _min, int _max) : CCC_Integer(N, V, _min, _max) {}
    void Save(IWriter*) override {}
};

void CCC_Register()
{
    // General
    CMD1(CCC_Help, "help");
    CMD1(CCC_Quit, "quit");
    // net990: команды интерфейса (ui_test, ui_open...) регистрирует xrUICore - IUserInterface::RegisterCommands
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD1(CCC_FrameHold, "frame_hold"); // net428
    CMD1(CCC_FlightDump, "flight_dump"); // net765
    CMD1(CCC_ResDump, "res_dump"); // net911
    CMD1(CCC_CamLock, "cam_lock"); // net779
#endif
    CMD1(CCC_Start, "start");
    CMD1(CCC_Disconnect, "disconnect");
    CMD1(CCC_SaveCFG, "cfg_save");
    CMD1(CCC_LoadCFG, "cfg_load");

#ifdef DEBUG
    CMD3(CCC_Mask, "mt_particles", &psDeviceFlags, mtParticles);

    CMD1(CCC_DbgStrCheck, "dbg_str_check");
    CMD1(CCC_DbgStrDump, "dbg_str_dump");

    CMD3(CCC_Mask, "mt_sound", &psDeviceFlags, mtSound);
    CMD3(CCC_Mask, "mt_physics", &psDeviceFlags, mtPhysics);
    CMD3(CCC_Mask, "mt_network", &psDeviceFlags, mtNetwork);

    // Events
    CMD1(CCC_E_Dump, "e_list");
    CMD1(CCC_E_Signal, "e_signal");

    CMD3(CCC_Mask, "rs_clear_bb", &psDeviceFlags, rsClearBB);

    // CMD4(CCC_Float, "r__dtex_range", &r__dtex_range, 5, 175 );
    // CMD3(CCC_Mask, "rs_constant_fps", &psDeviceFlags, rsConstantFPS );
#endif // DEBUG

#ifndef MASTER_GOLD
    CMD3(CCC_Mask, "rs_detail", &psDeviceFlags, rsDrawDetails);
    CMD3(CCC_Mask, "rs_render_statics", &psDeviceFlags, rsDrawStatic);
    CMD3(CCC_Mask, "rs_render_dynamics", &psDeviceFlags, rsDrawDynamic);
    CMD3(CCC_Mask, "rs_render_particles", &psDeviceFlags, rsDrawParticles);
    CMD3(CCC_Mask, "rs_wireframe", &psDeviceFlags, rsWireframe);
#endif

    // Render device states
    CMD4(CCC_Integer, "r__supersample", &ps_r__Supersample, 1, 8);
#ifdef DEBUG
    CMD4(CCC_SunshaftsIntensity, "r__sunshafts_intensity", &SunshaftsIntensity, 0.f, 1.f);
#endif
    CMD4(CCC_Integer, "r__wallmarks_on_skeleton", &ps_r__WallmarksOnSkeleton, 0, 1);

    CMD1(CCC_Editor, "rs_editor");

    CMD4(CCC_Integer, "rs_fps_limit", &ps_fps_limit, 30, 501);
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD4(CCC_Integer, "sdk_trace", &psSdkTrace, 0, 1);
#endif
    CMD4(CCC_Integer, "rs_fps_limit_in_menu", &ps_fps_limit_in_menu, 30, 501);
    CMD3(CCC_Mask, "rs_always_active", &psDeviceFlags, rsAlwaysActive);
    CMD3(CCC_Mask, "rs_v_sync", &psDeviceFlags, rsVSync);
    // CMD3(CCC_Mask, "rs_disable_objects_as_crows",&psDeviceFlags, rsDisableObjectsAsCrows );
    CMD1(CCC_Fullscreen, "rs_fullscreen");
    CMD1(CCC_Refresh60hz, "rs_refresh_60hz");
    CMD3(CCC_Mask, "rs_stats", &psDeviceFlags, rsStatistic);
    CMD1(CCC_StatDump, "stat_dump");
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD1(CCC_RdocCapture, "rdoc_capture"); // net332
    CMD1(CCC_RdocUI, "rdoc_ui");
    CMD1(CCC_RdocStatus, "rdoc_status");
    CMD4(CCC_RdocOnSwitch, "rdoc_capture_on_switch", &rdoc::capture_on_switch, 0, 1);
#endif
    CMD3(CCC_Mask, "rs_fps", &psDeviceFlags, rsShowFPS);
    CMD3(CCC_Mask, "rs_fps_graph", &psDeviceFlags, rsShowFPSGraph);
    CMD4(CCC_Float, "rs_vis_distance", &psVisDistance, 0.4f, 1.5f);
    CMD4(CCC_Float, "rs_far_min", &psFarMin, 0.f, 3000.f); // net688

    CMD3(CCC_Mask, "rs_cam_pos", &psDeviceFlags, rsCameraPos);
#ifdef DEBUG
    CMD3(CCC_Mask, "rs_occ_draw", &psDeviceFlags, rsOcclusionDraw);
// CMD4(CCC_Integer, "rs_skeleton_update", &psSkeletonUpdate, 2, 128 );
#endif // DEBUG

    CMD2(CCC_Gamma, "rs_c_gamma", &ps_gamma);
    CMD2(CCC_Gamma, "rs_c_brightness", &ps_brightness);
    CMD2(CCC_Gamma, "rs_c_contrast", &ps_contrast);
    // CMD4(CCC_Integer, "rs_vb_size", &rsDVB_Size, 32, 4096);
    // CMD4(CCC_Integer, "rs_ib_size", &rsDIB_Size, 32, 4096);

    // Texture manager
    CMD4(CCC_Integer, "texture_lod", &psTextureLOD, 0, 4);
    CMD4(CCC_Integer, "net_dedicated_sleep", &psNET_DedicatedSleep, 0, 64);

    // General video control
    CMD1(CCC_VidMonitor, "vid_monitor");
    CMD1(CCC_VidMode, "vid_mode");
    CMD1(CCC_VidWindowMode, "vid_window_mode");

#ifdef DEBUG
    CMD3(CCC_Token, "vid_bpp", &psDeviceMode.BitsPerPixel, vid_bpp_token);
#endif // DEBUG

    CMD1(CCC_VID_Reset, "vid_restart");

    // Sound
    CMD2(CCC_Float, "snd_volume_eff", &psSoundVEffects);
    CMD2(CCC_Float, "snd_volume_music", &psSoundVMusic);
    CMD1(CCC_SND_Restart, "snd_restart");
    CMD3(CCC_Mask, "snd_efx", &psSoundFlags, ss_EFX);
    CMD3(CCC_Mask, "snd_use_float32", &psSoundFlags, ss_UseFloat32);
    // net198: snd_targets (32) заменён на snd_voices: 0 - сколько даст
    // устройство (до 128), иначе 4..512. net201: snd_backend openal|miniaudio|null -
    // применяется snd_restart (на уровне тоже) или при следующем старте.
    CMD4(CCC_Integer, "snd_voices", &psSoundVoices, 0, 512);
    CMD3(CCC_Token, "snd_backend", &psSoundBackend, snd_backend_token);
    // net203 (S5): среда слушателя по геометрии уровня, где нет level.snd_env.
    CMD4(CCC_Integer, "snd_env_probe", &psSoundEnvProbe, 0, 1);
    CMD4(CCC_Integer, "snd_async_load", &psSoundAsyncLoad, 0, 1); // net930
    CMD4(CCC_Integer, "snd_async_late", &psSoundAsyncLate, 0, 5000); // net930, мс
    CMD4(CCC_Float, "snd_env_gain", &psSoundEnvGain, -20.f, 20.f); // net203b, дБ
    CMD4(CCC_Float, "snd_echo_gain", &psSoundEchoGain, -40.f, 20.f); // net210, дБ; -40 - эха нет
    CMD4(CCC_Float, "snd_deafness", &psSoundDeafness, 0.f, 3.f); // net211: оглушение, 0 - выкл
    CMD4(CCC_Integer, "snd_propagation", &psSoundPropagation, 0, 1); // net211: задержка d/343 с
    CMD4(CCC_Float, "snd_air_absorption", &psSoundAirAbsorption, 0.f, 4.f); // net367: 0 - выкл, 1 - ISO 9613-1
    CMD4(CCC_Float, "snd_wind_shadow", &psSoundWindShadow, 0.f, 2.f); // net375: «тень» ветра, 0 - выкл
    CMD4(CCC_Integer, "snd_channels", &psSoundOutputChannels, 0, 8); // net219: 0 - как у устройства, 2/4/6/8
    CMD1(CCC_SND_EnvForce, "snd_env_force");
    // net223 (S7): snd_acceleration и snd_cache_size убраны - ни на что не влияли
    // (строки в старом user.ltx дадут "! Unknown command" один раз, до сохранения).

#ifdef DEBUG
    CMD3(CCC_Mask, "snd_stats", &g_stats_flags, st_sound);
    CMD3(CCC_Mask, "snd_stats_min_dist", &g_stats_flags, st_sound_min_dist);
    CMD3(CCC_Mask, "snd_stats_max_dist", &g_stats_flags, st_sound_max_dist);
    CMD3(CCC_Mask, "snd_stats_ai_dist", &g_stats_flags, st_sound_ai_dist);
    CMD3(CCC_Mask, "snd_stats_info_name", &g_stats_flags, st_sound_info_name);
    CMD3(CCC_Mask, "snd_stats_info_object", &g_stats_flags, st_sound_info_object);

    CMD4(CCC_Integer, "error_line_count", &g_ErrorLineCount, 6, 1024);
#endif // DEBUG

    // Mouse
    CMD3(CCC_Mask, "mouse_invert", &psMouseInvert, 1);
    psMouseSens = 0.12f;
    CMD4(CCC_Float, "mouse_sens", &psMouseSens, 0.001f, 0.6f);

    // Gamepad
    CMD3(CCC_Mask, "gamepad_invert_x", &psControllerFlags, ControllerInvertX);
    CMD3(CCC_Mask, "gamepad_invert_y", &psControllerFlags, ControllerInvertY);
    CMD4(CCC_Float, "gamepad_stick_sens_x", &psControllerStickSensX, 0.00001f, 2.0f);
    CMD4(CCC_Float, "gamepad_stick_sens_y", &psControllerStickSensY, 0.00001f, 2.0f);
    CMD4(CCC_Float, "gamepad_stick_inner_deadzone", &psControllerStickInnerDeadZone, 0.0f, 1.0f);
    CMD4(CCC_Float, "gamepad_stick_outer_deadzone", &psControllerStickOuterDeadZone, 0.0f, 1.0f);
    //CMD4(CCC_Float, "gamepad_stick_angular_deadzone", &psControllerStickAngularDeadZone, 0.0f, 1.0f);
    CMD4(CCC_Float, "gamepad_sensor_sens", &psControllerSensorSens, 0.01f, 3.f);
    CMD4(CCC_Float, "gamepad_sensor_deadzone", &psControllerSensorDeadZone, 0.001f, 1.f);
    CMD3(CCC_Mask,  "gamepad_sensors_enable", &psControllerFlags, ControllerEnableSensors);
    CMD4(CCC_Float, "gamepad_cursor_autohide_time", &psControllerCursorAutohideTime, 0.5f, 3.f);

    // Camera
    CMD2(CCC_Float, "cam_inert", &psCamInert);
    CMD2(CCC_Float, "cam_slide_inert", &psCamSlideInert);

    CMD1(CCC_renderer, "renderer");
    CMD1(CCC_RendererSwitch, "renderer_switch");

    if (!GEnv.isDedicatedServer)
        CMD1(CCC_soundDevice, "snd_device");

    // psSoundRolloff = pSettings->r_float ("sound","rolloff"); clamp(psSoundRolloff, EPS_S, 2.f);
    psSoundOcclusionScale = pSettings->r_float("sound", "occlusion_scale");
    clamp(psSoundOcclusionScale, 0.1f, .5f);

    extern int g_Dump_Export_Obj;
    extern int g_Dump_Import_Obj;
#if XR_DIAG // net750: отладочные команды - только Debug/Mixed
    CMD4(CCC_Integer, "net_dbg_dump_export_obj", &g_Dump_Export_Obj, 0, 1);
    CMD4(CCC_Integer, "net_dbg_dump_import_obj", &g_Dump_Import_Obj, 0, 1);
#endif

#ifdef DEBUG
    CMD1(CCC_DumpOpenFiles, "dump_open_files");
#endif

    CMD1(CCC_ExclusiveMode, "input_exclusive_mode");
#if defined(XR_PLATFORM_WINDOWS) // XXX: enable (remove ifdef) when text console will be available on Linux
    extern int g_svTextConsoleUpdateRate;
    CMD4(CCC_Integer, "sv_console_update_rate", &g_svTextConsoleUpdateRate, 1, 100);
#endif
    extern int g_svDedicateServerUpdateReate;
    CMD4(CCC_Integer, "sv_dedicated_server_update_rate", &g_svDedicateServerUpdateReate, 1, 1000);

    CMD1(CCC_HideConsole, "hide");

#ifdef DEBUG
    extern BOOL debug_destroy;
    CMD4(CCC_Integer, "debug_destroy", &debug_destroy, 0, 1);

    extern int g_bShowRedText;
    CMD4(CCC_Integer, "debug_show_red_text", &g_bShowRedText, 0, 1);
#endif

    extern int ps_disable_lens_flare;
    // net551: небесная механика - солнце и луна по дате/времени игры (0 - направление солнца из пресетов)
    extern int ps_env_celestial;
    extern float ps_env_moon_light, ps_env_north, ps_env_night_ambient;
    CMD4(CCC_Float, "env_night_ambient", &ps_env_night_ambient, 0.f, 4.f); // net556
    extern int ps_env_date_offset;
    CMD4(CCC_Integer, "env_date_offset", &ps_env_date_offset, -400000, 400000); // net564: сдвиг даты мира, дни
    CMD4(CCC_Integer, "env_celestial", &ps_env_celestial, 0, 1);
    CMD4(CCC_Float, "env_moon_light", &ps_env_moon_light, 0.f, 8.f);
    CMD4(CCC_Float, "env_north", &ps_env_north, -180.f, 180.f);
    CMD4(CCC_Integer, "disable_lens_flare", &ps_disable_lens_flare, 0, 1);
};
