// net1173 (F5.2, doc/framework_plan.md §3.6): xrFrame - кадр по параметрам из консоли, без экрана (как Godot
// --headless + снимок). Поднимает движок со скрытым окном (xr::EngineDesc Window::Hidden), запускает игру,
// при --level переходит на уровень, ставит свободную камеру (SdkCamera) в заданную точку, ждёт --frames кадров
// (TAA, экспозиция, подгрузка) и пишет снимок через SdkScreenshot, затем quit. --software - программный адаптер
// (WARP), т.е. машина без видеокарты. Остальные ключи (-cop, -fsltx, -r_api ...) уходят движку как есть.
//   xrFrame.exe -cop --level zaton --pos 10,2,-30 --hpb 90,0,0 --fov 75 --frames 60 --size 1280x720 --out C:\\tmp\\zaton_01.png
//   xrFrame.exe -cop --level zaton --software --api d3d12 --out z
// --look x,y,z - смотреть в точку (вместо --hpb; heading X-Ray: 0 = +Z, 90° = -X). --npc <секция> [--anim <цикл>] [--at <с>] [--dist 3]: объект игры перед камерой под управлением сцены - кадр модели с
// анимацией на настоящем свете (F5.3, первый шаг). --hud - оставить интерфейс (по умолчанию снят).
// Снимок: --out <путь.png> - весь кадр в PNG по этому пути (SM_PNG_FILE); без --out - нумерованный jpeg в
// $screenshots$ (SM_NORMAL). --size WxH - режим кадра (vid_mode), иначе из user.ltx.
// Код возврата: 0 - снимок записан, 2 - актёр/уровень не поднялись за --timeout секунд.
// --serve (net1177): после первого кадра не выходить - уровень остаётся, следующие кадры по строкам stdin `frame --pos ... --out ...`
// (ответ `* xrFrame: done <файл>` и `* xrFrame: ready` в stdout), `frame quit` - выход. Кадр за секунды вместо минуты.
// --visual <ogf> (net1176): сырая модель вместо модели секции - --npc становится подставкой (без --npc - сталкер); путь полный или от gamedata\meshes.
#include "stdafx.h"
#include "Engine/xrEngine/x_ray.h"
#include "Engine/xrEngine/embed/embed.h"
#include "Engine/xrEngine/api/sound/Sound.h" // net1175: xrSound_Module()
#include "Engine/xrEngine/SdkCamera.h"
#include "Engine/xrEngine/IGame_Level.h"
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h" // net1177: IConsole_Command
#include "Engine/xrEngine/api/engine/pure.h"
#include "Game/xrGame/xrGame.h"
#include "Engine/xrEngine/api/render/xrRender.h"
#include "Engine/xrEngine/api/render/Render.h"
#include "Core/xrCore/CrashReport.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static RendererModuleList s_render_modules = {
    xray::render::render_dg::GetRendererModule(),
#ifdef XR_WITH_RENDER_NG
    xray::render::render_ng::GetRendererModule(), // net1382: ключ -rng - NG в xrFrame/стенде
#endif
};

struct FrameArgs
{
    std::string level, out, api, size, spawn = "all";
    std::string npc, anim; // --npc <секция> [--anim <цикл>] - объект в кадре перед камерой (--dist)
    std::string visual; // net1176: --visual <ogf> - сырая модель на подставке-секции (--npc; по умолчанию сталкер)
    float dist = 3.f;
    bool hud = false;
    Fvector pos{0, 0, 0}, hpb{0, 0, 0}, look{0, 0, 0};
    bool has_pos = false, has_hpb = false, has_look = false, software = false;
    std::string bench; // net1382: --bench <файл> - скрипт стенда (см. tools/bench/README)
    bool serve = false; // net1177: после кадра не выходить - ждать команды консоли `frame ...` из stdin
    float fov = 67.5f;
    int frames = 60;
    float at = -1.f; // net1196: --at <с> - снимок через столько секунд после старта --anim (кадр середины клипа, а не конца)
    int timeout_s = 600;
    std::string engine; // остаток для движка
};

static bool parse3(const char* s, Fvector& v)
{
    return s && std::sscanf(s, "%f,%f,%f", &v.x, &v.y, &v.z) == 3;
}

static void parse_into(FrameArgs& a, int argc, char* argv[], int first)
{
    for (int i = first; i < argc; ++i)
    {
        std::string k = argv[i];
        const char* v = i + 1 < argc ? argv[i + 1] : nullptr;
        auto take = [&](std::string& dst) { if (v) { dst = v; ++i; } };
        if (k == "--level") take(a.level);
        else if (k == "--out") take(a.out);
        else if (k == "--api") take(a.api);
        else if (k == "--size") take(a.size);
        else if (k == "--npc") take(a.npc);
        else if (k == "--anim") take(a.anim);
        else if (k == "--visual") take(a.visual);
        else if (k == "--dist") { if (v) { a.dist = float(std::atof(v)); ++i; } }
        else if (k == "--at") { if (v) { a.at = float(std::atof(v)); ++i; } }
        else if (k == "--hud") a.hud = true;
        else if (k == "--spawn") take(a.spawn);
        else if (k == "--pos") { a.has_pos = parse3(v, a.pos); ++i; }
        else if (k == "--hpb") { a.has_hpb = parse3(v, a.hpb); ++i; }
        else if (k == "--look") { a.has_look = parse3(v, a.look); ++i; }
        else if (k == "--fov") { if (v) { a.fov = float(std::atof(v)); ++i; } }
        else if (k == "--frames") { if (v) { a.frames = std::atoi(v); ++i; } }
        else if (k == "--timeout") { if (v) { a.timeout_s = std::atoi(v); ++i; } }
        else if (k == "--software") a.software = true;
        else if (k == "--serve") a.serve = true;
        else if (k == "--bench") take(a.bench);
        else
        {
            if (!a.engine.empty()) a.engine += ' ';
            a.engine += k;
        }
    }
}

static FrameArgs parse(int argc, char* argv[])
{
    FrameArgs a;
    parse_into(a, argc, argv, 1);
    return a;
}

// net1177: строка команды консоли -> argv (кавычки - для путей с пробелами)
static std::vector<std::string> split_args(pcstr line)
{
    std::vector<std::string> out;
    std::string cur; bool quoted = false, any = false;
    for (pcstr p = line ? line : ""; *p; ++p)
    {
        if (*p == '"') { quoted = !quoted; any = true; continue; }
        if (!quoted && (*p == ' ' || *p == '\t')) { if (any) { out.push_back(cur); cur.clear(); any = false; } continue; }
        cur += *p; any = true;
    }
    if (any) out.push_back(cur);
    return out;
}

// Шаги кадра: игра -> уровень -> камера -> прогрев -> снимок -> выход
class FrameController final : public pureFrame
{
    enum class Step { Init, WaitActor, Jump, WaitLevel, Camera, Subject, Warm, Shot, Flush, Idle, Done, Bench };
    FrameArgs m_a;
    Step m_step = Step::Init;
    int m_count = 0;
    u32 m_anim_start = 0; // net1196: время старта --anim (для --at)
    bool m_anim_pending = false; // net1199: при --at клип отдаётся после прогрева, не до (иначе доигрывал за прогрев)
    std::chrono::steady_clock::time_point m_t0 = std::chrono::steady_clock::now();
    std::string m_level_wanted;
    std::string m_vid_mode_old; // вернуть перед quit - quit пишет user.ltx
    u32 m_npc = u32(-1);
    bool m_visual_set = false; // net1176
    Fvector m_cam_pos{}, m_cam_hpb{};
    bool m_serving = false; // net1177: первый кадр снят, дальше - по запросам `frame`
    bool m_restored = false; // net1186
    // net1382: стенд - скрипт команд за один запуск (tools/bench/*.bench), метки `* bench:` разбирает tools/bench/bench_report.py
    struct BenchCmd { std::string op, arg; };
    std::vector<BenchCmd> m_bench;
    size_t m_bi = 0;
    bool m_bench_loaded = false;
    int m_bwait_frames = 0;
    bool m_bwait_time = false, m_bmeasure = false;
    std::string m_bwait_file; // mm22: команда file - ждать, пока файл появится
    std::chrono::steady_clock::time_point m_bwait_until, m_blast;
    std::string m_blabel;
    std::vector<float> m_bms;

public:
    // net1177: запрос из консоли (`frame --pos ... --out ...`): камера/объект/файл - свои, остальное (уровень, размер,
    // прогрев, dist, fov) наследуется; без --pos камера остаётся где была. `frame quit` - выход с восстановлением
    // настроек (просто `quit` тоже работает, но keypress_on_start/hud останутся в user.ltx как у кадра).
    void Request(pcstr line)
    {
        std::vector<std::string> tokens = split_args(line);
        if (tokens.size() == 1 && tokens[0] == "quit")
            return quit("quit requested (0)");
        if (m_step != Step::Idle)
        {
            Msg("! xrFrame: busy (step %d) - request ignored: %s", int(m_step), line ? line : "");
            return;
        }
        std::vector<char*> argv;
        for (auto& t : tokens) argv.push_back(t.data());
        FrameArgs r = m_a;
        r.has_pos = r.has_hpb = r.has_look = false;
        r.npc.clear(); r.visual.clear(); r.anim.clear(); r.out.clear(); r.at = -1.f;
        parse_into(r, int(argv.size()), argv.data(), 0);
        if (m_npc != u32(-1))
        {
            xrGameNpcRemove(m_npc); // подставка прошлого кадра
            m_npc = u32(-1);
        }
        m_visual_set = false;
        m_a = r;
        m_t0 = std::chrono::steady_clock::now();
        m_count = 0;
        m_anim_start = 0;
        m_anim_pending = false;
        m_step = Step::WaitActor; // другой --level - переход; иначе сразу камера
        Msg("* xrFrame: request: %s", line ? line : "");
    }
    int result = 2;
    explicit FrameController(const FrameArgs& a) : m_a(a) { Device.seqFrame.Add(this, REG_PRIORITY_LOW); }

    bool timed_out() const
    {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - m_t0).count() > m_a.timeout_s;
    }
    // net1186: вернуть настройки на любом выходе (quit из stdin, Ctrl+C, таймаут) - до cfg_save; раньше только из quit(),
    // и `hud_draw 0`/`keypress_on_start 0` оставались в user.ltx игры
    ~FrameController() { restore(); Device.seqFrame.Remove(this); } // pureFrame без виртуального деструктора
    void restore()
    {
        if (m_restored)
            return;
        m_restored = true;
        ExecuteConsoleCommand("keypress_on_start 1"); // вернуть как было - quit пишет user.ltx
        if (!m_a.hud)
        {
            ExecuteConsoleCommand("hud_draw 1");
            ExecuteConsoleCommand("hud_crosshair 1");
        }
        if (!m_vid_mode_old.empty())
        {
            string256 cmd;
            xr_sprintf(cmd, "vid_mode %s", m_vid_mode_old.c_str());
            ExecuteConsoleCommand(cmd);
        }
    }
    void quit(const char* why)
    {
        Msg("* xrFrame: %s", why);
        m_step = Step::Done;
        restore();
        ExecuteConsoleCommand("quit");
    }
    // ---- net1382: стенд ----
    static std::string trim(const std::string& t)
    {
        size_t b = t.find_first_not_of(" \t\r\n"), e = t.find_last_not_of(" \t\r\n");
        return b == std::string::npos ? std::string() : t.substr(b, e - b + 1);
    }
    bool bench_load()
    {
        std::ifstream f(m_a.bench);
        if (!f)
            return false;
        std::string line;
        while (std::getline(f, line))
        {
            line = trim(line);
            if (line.empty() || line[0] == '#')
                continue;
            size_t sp = line.find_first_of(" \t");
            BenchCmd c;
            c.op = line.substr(0, sp);
            c.arg = sp == std::string::npos ? std::string() : trim(line.substr(sp + 1));
            m_bench.push_back(c);
        }
        Msg("* bench: script '%s', %zu commands", m_a.bench.c_str(), m_bench.size());
        return true;
    }
    void bench_cam(const std::string& arg)
    {
        // cam actor | cam x,y,z hpb h,p,b [fov F] | cam x,y,z look x,y,z [fov F]
        std::vector<std::string> t = split_args(arg.c_str());
        Fvector p = m_cam_pos, h = m_cam_hpb;
        float fov = m_a.fov;
        if (!t.empty() && t[0] == "actor")
        {
            float a3[3] = {}, heading = 0.f;
            if (xrGameActorGetPosition(a3))
            {
                p.set(a3[0], a3[1] + 1.65f, a3[2]);
                if (xrGameActorGetDirection(&heading))
                    h.set(heading, 0.f, 0.f);
            }
        }
        else if (t.size() >= 3 && parse3(t[0].c_str(), p))
        {
            Fvector v;
            if (t[1] == "hpb" && parse3(t[2].c_str(), v))
                h.set(deg2rad(v.x), deg2rad(v.y), deg2rad(v.z));
            else if (t[1] == "look" && parse3(t[2].c_str(), v))
            {
                Fvector d; d.sub(v, p); d.normalize_safe();
                Fvector yaw; yaw.set(d.x, 0.f, d.z); yaw.normalize_safe();
                h.x = yaw.x < 0 ? acosf(yaw.z) : 2 * PI - acosf(yaw.z);
                h.y = asinf(d.y);
                h.z = 0.f;
            }
            for (size_t i = 3; i + 1 < t.size(); ++i)
                if (t[i] == "fov")
                    fov = float(std::atof(t[i + 1].c_str()));
        }
        else
        {
            Msg("! bench: cam: bad arguments '%s'", arg.c_str());
            return;
        }
        SdkCameraSet(p, h, fov);
        m_cam_pos = p; m_cam_hpb = h;
        if (t.empty() || t[0] != "actor")
        {
            Fvector dir; dir.setHP(h.x, 0.f);
            Fvector feet; feet.mad(p, dir, -1.0f); // актёр за камерой - онлайн-пузырь A-Life (как в Step::Camera)
            xrGameActorSetPosition(feet.x, feet.y, feet.z);
        }
        Msg("* bench: cam pos (%.2f %.2f %.2f) hpb (%.1f %.1f %.1f) fov %.1f", p.x, p.y, p.z, rad2deg(h.x), rad2deg(h.y), rad2deg(h.z), fov);
    }
    void bench_end_measure()
    {
        m_bmeasure = false;
        std::vector<float> v = m_bms;
        std::sort(v.begin(), v.end());
        const size_t n = v.size();
        double sum = 0; for (float x : v) sum += x;
        auto pc = [&](double q) { return n ? v[std::min(n - 1, size_t(q * double(n)))] : 0.f; };
        Msg("* bench: end %s frames=%zu ms mean/p50/p95/max %.2f/%.2f/%.2f/%.2f", m_blabel.c_str(), n, n ? sum / double(n) : 0.0, pc(0.5), pc(0.95), n ? v.back() : 0.f);
    }
    void bench_tick()
    {
        if (!m_bench_loaded)
        {
            m_bench_loaded = true;
            if (!bench_load())
                return quit("bench script not found - quit (2)");
        }
        if (Device.dwPrecacheFrame)
            return;
        const auto now = std::chrono::steady_clock::now();
        if (m_bmeasure)
        {
            m_bms.push_back(std::chrono::duration<float, std::milli>(now - m_blast).count());
            m_blast = now;
            if (now >= m_bwait_until)
                bench_end_measure();
            return;
        }
        if (m_bwait_frames > 0)
        {
            --m_bwait_frames;
            return;
        }
        if (m_bwait_time)
        {
            if (now < m_bwait_until)
                return;
            m_bwait_time = false;
        }
        if (!m_bwait_file.empty())
        {
            const bool here = std::ifstream(m_bwait_file, std::ios::binary).good();
            if (!here && now < m_bwait_until)
                return;
            Msg("%s bench: file %s %s", here ? "*" : "!", m_bwait_file.c_str(), here ? "is here" : "has not appeared");
            m_bwait_file.clear();
        }
        while (m_bi < m_bench.size())
        {
            const BenchCmd c = m_bench[m_bi++];
            if (c.op == "cam") bench_cam(c.arg);
            else if (c.op == "cmd")
            {
                // несколько команд через ';'
                size_t b = 0;
                while (b <= c.arg.size())
                {
                    size_t e = c.arg.find(';', b);
                    std::string one = trim(c.arg.substr(b, e == std::string::npos ? std::string::npos : e - b));
                    if (!one.empty())
                    {
                        Msg("* bench: cmd %s", one.c_str());
                        ExecuteConsoleCommand(one.c_str());
                    }
                    if (e == std::string::npos) break;
                    b = e + 1;
                }
            }
            else if (c.op == "warm") { m_bwait_frames = std::atoi(c.arg.c_str()); return; }
            else if (c.op == "wait") { m_bwait_time = true; m_bwait_until = now + std::chrono::milliseconds(int(std::atof(c.arg.c_str()) * 1000.f)); return; }
            else if (c.op == "file") // mm22: file <секунд> <путь>
            {
                const size_t space = c.arg.find(' ');
                m_bwait_file = space == std::string::npos ? std::string() : trim(c.arg.substr(space + 1));
                m_bwait_until = now + std::chrono::milliseconds(int(std::atof(c.arg.c_str()) * 1000.f));
                return;
            }
            else if (c.op == "measure")
            {
                // measure <секунд> <метка>
                std::vector<std::string> t = split_args(c.arg.c_str());
                const float sec = t.empty() ? 10.f : float(std::atof(t[0].c_str()));
                m_blabel = t.size() > 1 ? t[1] : "stage";
                m_bms.clear();
                m_bmeasure = true;
                m_blast = now;
                m_bwait_until = now + std::chrono::milliseconds(int(sec * 1000.f));
                Msg("* bench: begin %s", m_blabel.c_str());
                return;
            }
            else if (c.op == "mark") Msg("* bench: mark %s", c.arg.c_str());
            else if (c.op == "shot")
            {
                SdkScreenshot(IRender::SM_PNG_FILE, c.arg.c_str());
                Msg("* bench: shot %s", c.arg.c_str());
                m_bwait_frames = 5;
                return;
            }
            else if (c.op == "pair")
            {
                // r__step_pair all: кадр П, кадр А (DG), кадр Б; сравнение само пишет `r__step_compare` в лог
                Msg("* bench: pair %s", c.arg.c_str());
                ExecuteConsoleCommand("r__step_pair all");
                m_bwait_frames = c.arg.empty() ? 150 : std::atoi(c.arg.c_str());
                return;
            }
            else if (c.op == "quit") { result = 0; return quit("bench done (0)"); }
            else Msg("! bench: unknown command '%s'", c.op.c_str());
        }
        result = 0;
        quit("bench done (0)");
    }

    void OnFrame() override
    {
        if (m_step != Step::Done && m_step != Step::Flush && m_step != Step::Idle && timed_out())
            return quit("timeout - quit (2)");
        switch (m_step)
        {
        case Step::Init:
            // ЗП после загрузки ждёт нажатия клавиши (экран загрузки, CGamePersistent::update_game_loaded) - без экрана
            // нажимать некому: keypress_on_start 0 на время кадра (перед quit возвращается 1)
            ExecuteConsoleCommand("keypress_on_start 0");
            if (!m_a.hud)
            {
                // кадр без интерфейса: прицел, миникарта, сообщения; перед quit возвращается
                ExecuteConsoleCommand("hud_draw 0");
                ExecuteConsoleCommand("hud_crosshair 0");
            }
            if (!m_a.size.empty() && Console)
            {
                if (pcstr cur = Console->GetToken("vid_mode"))
                    m_vid_mode_old = cur;
                string256 cmd;
                xr_sprintf(cmd, "vid_mode %s", m_a.size.c_str()); // WxH из списка режимов монитора
                ExecuteConsoleCommand(cmd);
                ExecuteConsoleCommand("vid_restart"); // применить до загрузки уровня
            }
            m_step = Step::WaitActor;
            return;
        case Step::WaitActor:
            if (!xrGameActorReady())
                return;
            if (!m_a.level.empty() && (!SdkLevelName() || xr_strcmpi(SdkLevelName(), m_a.level.c_str()) != 0))
            {
                string256 cmd;
                xr_sprintf(cmd, "jump_to_level %s", m_a.level.c_str());
                Msg("* xrFrame: level '%s' -> '%s'", SdkLevelName() ? SdkLevelName() : "", m_a.level.c_str());
                ExecuteConsoleCommand(cmd);
                m_count = 0;
                m_step = Step::WaitLevel;
                return;
            }
            m_step = Step::Camera;
            return;
        case Step::WaitLevel:
            // переход: актёр исчезает и появляется заново уже на новом уровне
            if (++m_count < 10 || !xrGameActorReady() || !SdkLevelName() || xr_strcmpi(SdkLevelName(), m_a.level.c_str()) != 0)
                return;
            m_count = 0;
            m_step = Step::Camera;
            return;
        case Step::Camera:
            if (!SdkCameraAttach())
                return;
            {
                Fvector p, h; float f;
                SdkCameraGet(p, h, f);
                // net1176: без --pos камера - у актёра (глаза, его направление), а не там, где оказалась свободная
                // камера до первого кадра (ноль с мусорным heading - кадр был пустым)
                if (!m_a.has_pos && m_serving)
                {
                    p = m_cam_pos; h = m_cam_hpb; // net1177: запрос без --pos - камера прошлого кадра
                }
                else if (!m_a.has_pos)
                {
                    float a3[3] = {}, heading = 0.f;
                    if (xrGameActorGetPosition(a3))
                    {
                        p.set(a3[0], a3[1] + 1.65f, a3[2]);
                        if (xrGameActorGetDirection(&heading))
                            h.set(heading, 0.f, 0.f);
                    }
                }
                if (m_a.has_pos) p = m_a.pos;
                if (m_a.has_hpb) h.set(deg2rad(m_a.hpb.x), deg2rad(m_a.hpb.y), deg2rad(m_a.hpb.z));
                if (m_a.has_look) // смотреть в точку: heading/pitch как в CSdkCamera::Attach (k = (-cp*sh, sp, cp*ch))
                {
                    Fvector d; d.sub(m_a.look, p); d.normalize_safe();
                    Fvector yaw; yaw.set(d.x, 0.f, d.z); yaw.normalize_safe();
                    h.x = yaw.x < 0 ? acosf(yaw.z) : 2 * PI - acosf(yaw.z);
                    h.y = asinf(d.y);
                    h.z = 0.f;
                }
                SdkCameraSet(p, h, m_a.fov);
                m_cam_pos = p; m_cam_hpb = h;
                // Актёр - центр «онлайн-пузыря» A-Life: объекты дальше дистанции переключения живут офлайн и в кадр не
                // попадают (первый прогон: NPC заспавнен, но так и не стал alive - актёр остался на старте). Ставим
                // актёра за камерой, на уровне ног, спиной к ней не нужно - в кадре его нет (свободная камера)
                if (m_a.has_pos)
                {
                    Fvector dir; dir.setHP(h.x, 0.f);
                    Fvector feet; feet.mad(p, dir, -1.0f); // высота - камеры: на землю опустит физика, а под землю не уйдёт
                    xrGameActorSetPosition(feet.x, feet.y, feet.z);
                }
                Msg("* xrFrame: camera pos (%.2f %.2f %.2f) hpb (%.1f %.1f %.1f) fov %.1f, warm-up %d frames", p.x, p.y, p.z,
                    rad2deg(h.x), rad2deg(h.y), rad2deg(h.z), m_a.fov, m_a.frames);
            }
            m_count = 0;
            m_step = !m_a.bench.empty() ? Step::Bench : ((m_a.npc.empty() && m_a.visual.empty()) ? Step::Warm : Step::Subject);
            return;
        case Step::Subject:
            // F5.3 (первый шаг): объект игры перед камерой - спавн секции на --dist по направлению взгляда, на уровне
            // ног камеры, под управлением сцены (без ИИ), цикл --anim, взгляд в камеру. Это и есть «передать модель,
            // применить анимацию, получить вид» для секций игры (NPC, монстры). net1176 (F5.3, шаг 2): сырой OGF без
            // секции - --visual: секция служит подставкой (скелет, аниматор, место на уровне), модель подменяется
            // xrGameNpcSetVisual - её .omf приходят по ссылкам из самого .ogf, как в игре при смене костюма.
            if (m_npc == u32(-1))
            {
                if (m_a.npc.empty())
                    m_a.npc = "sim_default_stalker_0"; // подставка по умолчанию - человек: под большинство моделей и .omf
                Fvector dir; dir.setHP(m_cam_hpb.x, 0.f);
                Fvector at; at.mad(m_cam_pos, dir, m_a.dist); // высота камеры - на землю опустит физика (первый прогон:
                                                              // y-1.7 оказался под землёй, NPC в кадр не попал)
                m_npc = xrGameSpawnNpc(m_a.npc.c_str(), at.x, at.y, at.z);
                if (m_npc == u32(-1))
                    return quit("spawn refused - quit (2)");
                Msg("* xrFrame: subject '%s' id %u at (%.2f %.2f %.2f)", m_a.npc.c_str(), m_npc, at.x, at.y, at.z);
                m_count = 0;
                return;
            }
            if (!xrGameNpcAlive(m_npc))
            {
                if (++m_count > 600) return quit("subject did not appear - quit (2)");
                return;
            }
            xrGameNpcScriptControl(m_npc, true);
            if (!m_a.visual.empty() && !m_visual_set)
            {
                // Подмена модели - отдельным кадром: reload() скелета и аниматора идёт внутри, цикл --anim проверяем уже
                // по новому набору анимаций. Путь - полный, или относительно $game_meshes$ (без .ogf можно).
                m_visual_set = true;
                if (xrGameNpcSetVisual(m_npc, m_a.visual.c_str()))
                    Msg("* xrFrame: subject visual '%s'", m_a.visual.c_str());
                else
                    Msg("! xrFrame: visual '%s' not found or refused - keeping section model", m_a.visual.c_str());
                return;
            }
            {
                float pos3[3] = {};
                xrGameNpcGetPosition(m_npc, pos3);
                Msg("* xrFrame: subject alive after %d frames at (%.2f %.2f %.2f)", m_count, pos3[0], pos3[1], pos3[2]);
                // Объект опустился на землю (второй прогон: с 2.0 до -7.3 - камера оказалась на 9 м выше, в кронах);
                // камеру - к нему: на --dist перед ним на высоте груди, взгляд на грудь (если --look не задан)
                if (!m_a.has_look)
                {
                    Fvector chest{ pos3[0], pos3[1] + 1.2f, pos3[2] };
                    Fvector dir; dir.setHP(m_cam_hpb.x, 0.f);
                    Fvector cam; cam.mad(chest, dir, -m_a.dist); cam.y = chest.y + 0.3f;
                    Fvector d; d.sub(chest, cam); d.normalize_safe();
                    Fvector yaw; yaw.set(d.x, 0.f, d.z); yaw.normalize_safe();
                    Fvector h{ yaw.x < 0 ? acosf(yaw.z) : 2 * PI - acosf(yaw.z), asinf(d.y), 0.f };
                    SdkCameraSet(cam, h, m_a.fov);
                    m_cam_pos = cam; m_cam_hpb = h;
                    Msg("* xrFrame: camera moved to subject: (%.2f %.2f %.2f) hpb (%.1f %.1f 0)", cam.x, cam.y, cam.z, rad2deg(h.x), rad2deg(h.y));
                }
                float look[3] = { m_cam_pos.x, m_cam_pos.y, m_cam_pos.z };
                pcstr anim = m_a.anim.empty() ? nullptr : m_a.anim.c_str();
                if (anim && !xrGameNpcHasAnimation(m_npc, anim))
                {
                    Msg("! xrFrame: subject has no animation '%s' - idle", anim);
                    anim = nullptr;
                }
                if (m_a.at >= 0.f && anim)
                {
                    xrGameNpcAction(m_npc, nullptr, nullptr, look); // пока только взгляд; клип - после прогрева (--at)
                    m_anim_pending = true;
                }
                else
                {
                    xrGameNpcAction(m_npc, anim, nullptr, look);
                    m_anim_start = Device.dwTimeGlobal;
                }
            }
            m_count = 0;
            m_step = Step::Warm;
            return;
        case Step::Warm:
            if (Device.dwPrecacheFrame) // прогрев ресурсов движка ещё идёт - экран загрузки не снят
                return;
            if (++m_count < m_a.frames)
                return;
            if (m_anim_pending)
            {
                xrGameNpcAction(m_npc, m_a.anim.c_str(), nullptr, nullptr);
                m_anim_start = Device.dwTimeGlobal;
                m_anim_pending = false;
                Msg("* xrFrame: animation '%s' started after warm-up, shot in %.2f s", m_a.anim.c_str(), m_a.at);
            }
            if (m_a.at >= 0.f && m_anim_start && Device.dwTimeGlobal - m_anim_start < u32(m_a.at * 1000.f))
                return; // --at: ждём нужный момент клипа
            m_step = Step::Shot;
            return;
        case Step::Shot:
            if (m_a.out.empty())
                SdkScreenshot(IRender::SM_NORMAL, nullptr);
            else
                SdkScreenshot(IRender::SM_PNG_FILE, m_a.out.c_str()); // весь кадр, PNG по пути
            Msg("* xrFrame: screenshot requested (%s)", m_a.out.empty() ? "numbered jpeg, $screenshots$" : m_a.out.c_str());
            result = 0;
            m_count = 0;
            m_step = Step::Flush;
            return;
        case Step::Flush:
            if (++m_count < 5) // снимок пишется асинхронно - дать кадрам пройти
                return;
            if (m_a.serve)
            {
                // net1177: движок и уровень остаются - следующий кадр по команде `frame ...` без 30+ с загрузки
                m_serving = true;
                m_step = Step::Idle;
                Msg("* xrFrame: done %s", m_a.out.empty() ? "" : m_a.out.c_str());
                Msg("* xrFrame: ready"); // хост ждёт эту строку в stdout
                return;
            }
            return quit("done (0)");
        case Step::Idle:
            return;
        case Step::Bench:
            bench_tick();
            return;
        case Step::Jump:
        case Step::Done:
            return;
        }
    }
};

// net1177: команда консоли `frame <аргументы xrFrame>` - приходит строкой stdin через CStdioConsole (-console_stdio)
class CCC_Frame final : public IConsole_Command
{
    FrameController* m_c;
public:
    CCC_Frame(pcstr name, FrameController* c) : IConsole_Command(name), m_c(c) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override { m_c->Request(args); }
    void Info(TInfo& I) override { xr_strcpy(I, "frame [--pos x,y,z] [--hpb|--look] [--fov] [--npc|--visual] [--anim] [--at с] [--out file.png] | frame quit"); }
};

static int frame_main(int argc, char* argv[])
{
    FrameArgs a = parse(argc, argv);
    if (!a.bench.empty() && a.timeout_s == 600)
        a.timeout_s = 6 * 3600; // net1382: стенд идёт дольше обычного кадра
    std::string cmd = a.engine;
    if (cmd.find("-start") == std::string::npos && cmd.find("-load") == std::string::npos)
        cmd += " -start server(" + a.spawn + "/single/alife) client(localhost)";

    xr::EngineDesc desc;
    desc.window = xr::EngineDesc::Window::Hidden;
    desc.render = xr::EngineDesc::Render::DG;
    desc.device = a.software ? xr::EngineDesc::Device::Software : xr::EngineDesc::Device::Auto;
    desc.console = xr::EngineDesc::Console::Stdio;
    desc.sound = false;
    desc.input = false;
    desc.ui = a.hud; // net1441: с --hud поднимается и новый интерфейс (RmlUi) - стенд stand_ui.bat; без --hud кадр без интерфейса
    desc.api = a.api.empty() ? nullptr : a.api.c_str();
    desc.command_line = cmd.c_str();

    xr::Engine* engine = xr::Engine::Create(desc, &xrGame, s_render_modules, xrSound_Module());
    std::printf("xrFrame: %s\n", engine->CommandLineUsed().c_str());
    std::fflush(stdout);
    int result;
    {
        engine->Begin();
        FrameController controller(a);
        if (a.serve && Console)
            Console->AddCommand(xr_new<CCC_Frame>("frame", &controller)); // консоль удалит сама
        while (!engine->ExitRequested())
            engine->Frame();
        result = controller.result;
        engine->End();
    }
    delete engine;
    return result;
}

int main(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
        if (std::strstr(argv[i], "-xr_dump_process"))
            return xray::crash::DumpProcessMain(argv[i]);
    return frame_main(argc, argv);
}
