#include "stdafx.h"
// net1373 (NG1a, doc/ng_plan.md): граф кадра NG - описание фаз и сверка с тем, что они делают. См. ng_frame_graph.h.

#include "Engine/Render/xrRenderNG/ng_frame_graph.h"
#include "Engine/Render/xrRenderNG/ng_lights.h"
#include "Engine/Render/xrRender/SH_RT.h"

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace xray::render::RENDER_NAMESPACE::ng
{
int ps_ng_graph = 0;
bool g_trace = false;

namespace
{
// ---- описание ----------------------------------------------------------------------------------------------
// Входы/выходы фаз - по коду CRender::rp_* (r2_R_render.cpp). Ресурсы - логические; у части есть цели рендера
// (k_logical), остальное - данные ЦП/GPU вне целей (списки отсечения, запросы, Hi-Z). Описание черновое: сверка
// `ng_graph 2` покажет расхождения с тем, что фаза привязывает на деле.
// in - читает; out - пишет (производит); bind - привязывает как цель/глубину без производства (тест глубины, запросы,
// захват). Сверка `ng_graph 2` флагует `!` только привязку, которой нет ни в out, ни в bind; «declared, not bound» -
// справка (очистки, compute и UAV не идут через set_RT).
// Калибровка 15.11 по логу прогона `ng_graph 2` (rp_rain_sync привязывает цели захвата зондов и G-буфер/накопитель
// главного кадра - захват `dg_capture` идёт внутри этой фазы).
constexpr Decl k_decls[] = {
    {"rp_zprefill", {}, {"cull_z"}, {}},
    {"rp_sync", {"gpu_prev_frame"}, {"cull_main"}, {}},
    {"rp_scene_prepare", {}, {"zbuffer", "gbuf", "view_z", "velocity"}, {}},
    {"rp_gbuffer", {"cull_main", "gd_inst", "hiz"}, {"zbuffer", "gbuf", "view_z", "velocity", "hiz"}, {}},
    {"rp_light_vis", {"zbuffer", "cull_main"}, {"light_vis_q"}, {"final", "zbuffer"}},
    {"rp_gbuffer_late", {"cull_main"}, {"zbuffer", "gbuf", "view_z", "velocity"}, {}},
    {"rp_hud_ui", {}, {"zbuffer", "gbuf", "velocity"}, {}},
    {"rp_wallmarks", {"zbuffer"}, {"gbuf"}, {}},
    {"rp_gbuffer_depth", {"zbuffer"}, {"view_z"}, {}},
    {"rp_flush_occq", {"light_vis_q"}, {"light_vis"}, {}},
    {"rp_msaa_edges", {"gbuf"}, {"zbuffer"}, {}},
    {"rp_rain_sync", {}, {"cull_rain", "probe_capture"}, {"zbuffer", "gbuf", "accum"}},
    {"rp_light_only", {"gbuf", "view_z", "light_vis"}, {"accum"}, {"zbuffer"}},
    {"rp_sun", {"gbuf", "view_z", "zbuffer", "cull_main"}, {"smap", "accum"}, {"zbuffer"}},
    {"rp_self_illum", {"gbuf"}, {"accum"}, {"zbuffer"}},
    {"rp_lights", {"gbuf", "view_z", "light_vis", "cull_rain"}, {"smap", "accum"}, {"zbuffer"}},
    {"rp_combine", {"gbuf", "view_z", "accum", "zbuffer", "velocity", "smap", "lum_hist", "taa_hist"},
        {"hdr", "scene", "lum", "bloom", "ao", "final", "taa_hist"}, {"zbuffer", "gbuf"}},
};

// ресурсы, которые приходят из прошлого кадра или от других подсистем - чтение без записи в этом кадре не ошибка
constexpr pcstr k_external[] = {"gpu_prev_frame", "gd_inst", "hiz", "lum_hist", "taa_hist", "cull_rain"};

// логический ресурс -> цели рендера (имена CRT)
struct Logical
{
    pcstr name;
    pcstr rts[8];
};

constexpr Logical k_logical[] = {
    {"zbuffer", {"$user$msaadepth", "$user$base_depth", "$user$depth"}},
    {"gbuf", {"$user$normal", "$user$albedo"}},
    {"view_z", {"$user$position"}},
    {"velocity", {"$user$velocity"}},
    {"accum", {"$user$accum", "$user$accum_temp"}},
    {"scene", {"$user$dg_scene"}},
    {"hdr", {"$user$generic0", "$user$generic0_r", "$user$generic1", "$user$generic1_r", "$user$generic2", "$user$generic"}},
    {"lum", {"$user$lum_t64", "$user$lum_t8", "$user$tonemap_src", "$user$tonemap", "$user$luminance"}},
    {"bloom", {"$user$bloom1", "$user$bloom2"}},
    {"ao", {"$user$ssao_temp", "$user$half_depth"}},
    {"smap", {"$user$smap_surf", "$user$smap_depth", "$user$smap_rain", "$user$smap_depth_minmax"}},
    {"probe_capture", {"$user$dg_capl_"}}, // грани захвата зондов (префикс)
};

// логический ресурс цели по имени CRT; пусто - в таблице нет. Имена целей DG - `$user$dg|имя` (приставка рендера
// «dg|»): её отбрасываем. Сначала точное совпадение, затем по префиксу (generic0_r, luminance_1, accum_temp...)
std::string logical_of(std::string rt)
{
    if (rt.rfind("$user$dg|", 0) == 0)
        rt = "$user$" + rt.substr(9);
    for (const Logical& l : k_logical)
        for (pcstr r : l.rts)
            if (r && rt == r)
                return l.name;
    if (rt.rfind("$user$base_depth", 0) == 0)
        return "zbuffer";
    if (rt.rfind("$user$base_", 0) == 0) // задний буфер: $user$base_N
        return "final";
    for (const Logical& l : k_logical)
        for (pcstr r : l.rts)
            if (r && rt.rfind(r, 0) == 0)
                return l.name;
    return {};
}

bool has_rt(pcstr logical)
{
    for (const Logical& l : k_logical)
        if (0 == xr_strcmp(l.name, logical))
            return true;
    return std::string(logical) == "final";
}

bool contains(const pcstr* list, size_t n, pcstr what)
{
    for (size_t i = 0; i < n; ++i)
        if (list[i] && 0 == xr_strcmp(list[i], what))
            return true;
    return false;
}

// ---- узлы NG (net1374) --------------------------------------------------------------------------------------
std::vector<const Node*> g_nodes;

// фазы кадра по порядку, узлы NG - сразу после своей фазы (включённые и выключенные: описание графа полное)
std::vector<Decl> ordered_decls()
{
    std::vector<Decl> v;
    v.reserve(std::size(k_decls) + g_nodes.size());
    for (const Decl& d : k_decls)
    {
        v.push_back(d);
        for (const Node* n : g_nodes)
            if (0 == xr_strcmp(n->after, d.name))
                v.push_back(n->decl);
    }
    return v;
}

const Decl* find_decl(pcstr name)
{
    for (const Decl& d : k_decls)
        if (0 == xr_strcmp(d.name, name))
            return &d;
    for (const Node* n : g_nodes)
        if (0 == xr_strcmp(n->decl.name, name))
            return &n->decl;
    return nullptr;
}

// ---- запись привязок ---------------------------------------------------------------------------------------
std::mutex g_mu;
std::vector<std::string> g_order; // фазы кадра по порядку выполнения
std::map<std::string, std::set<const void*>> g_bound; // фаза -> привязанные цели/глубины
thread_local pcstr t_phase = nullptr;
std::thread::id g_main_thread;

const char* bucket()
{
    return t_phase ? t_phase : "(outside phases / worker)";
}

void join(std::string& out, const std::set<std::string>& s)
{
    for (const std::string& v : s)
    {
        if (!out.empty())
            out += ", ";
        out += v;
    }
    if (out.empty())
        out = "-";
}
} // namespace

// пробный узел: ничего не делает, только подтверждает, что узел встроился в кадр (ng_test_node 1)
namespace
{
bool g_test_logged = false;
bool test_enabled()
{
    if (ps_ng_test_node <= 0)
        g_test_logged = false;
    return ps_ng_test_node > 0;
}
void test_run()
{
    if (!g_test_logged)
    {
        g_test_logged = true;
        Msg("* ng node: ng_test_node ran after rp_gbuffer_depth (frame %u)", RHost().Frame().dwFrame);
    }
}
const Node k_test_node = {{"ng_test_node", {"view_z"}, {}, {}}, "rp_gbuffer_depth", &test_enabled, &test_run};
} // namespace

int ps_ng_test_node = 0;

void register_node(const Node* node)
{
    if (node)
        g_nodes.push_back(node);
}

void clear_nodes()
{
    stress_release(); // net1384: лампы стенда ng_light_stress - до сноса модуля
    g_nodes.clear();
}

void register_builtin_nodes()
{
    clear_nodes();
    register_node(&k_test_node);
    register_light_nodes(); // net1375 (NG2a)
}

int nodes_after(pcstr phase, const Node** out, int max)
{
    int n = 0;
    for (const Node* node : g_nodes)
        if (n < max && 0 == xr_strcmp(node->after, phase) && (!node->enabled || node->enabled()))
            out[n++] = node;
    return n;
}

void dump_graph()
{
    const std::vector<Decl> decls = ordered_decls();
    Msg("* ng graph: %u nodes (%u NG), edges = who writes, who reads", u32(decls.size()), u32(g_nodes.size()));
    std::map<std::string, std::string> writer; // ресурс -> последняя фаза, которая его писала
    std::map<std::string, std::pair<u32, u32>> span; // ресурс -> (первая запись, последнее чтение) по номеру узла
    std::set<std::string> read_somewhere;
    u32 problems = 0, index = 0;
    for (const Decl& d : decls)
    {
        ++index;
        std::string edges;
        for (pcstr in : d.in)
        {
            if (!in)
                break;
            read_somewhere.insert(in);
            span[in].second = index;
            const auto it = writer.find(in);
            if (it != writer.end())
                edges += std::string(edges.empty() ? "" : ", ") + in + "<-" + it->second;
            else if (contains(k_external, std::size(k_external), in))
                edges += std::string(edges.empty() ? "" : ", ") + in + "<-(external)";
            else
            {
                edges += std::string(edges.empty() ? "" : ", ") + in + "<-?";
                ++problems;
                Msg("! ng graph: %s reads '%s' - nobody writes it earlier in the frame", d.name, in);
            }
        }
        std::string outs;
        for (pcstr out : d.out)
        {
            if (!out)
                break;
            writer[out] = d.name;
            if (!span.count(out))
                span[out] = {index, index};
            else if (span[out].second < index)
                span[out].second = index; // запись тоже держит ресурс живым
            outs += std::string(outs.empty() ? "" : ", ") + out;
        }
        Msg("*   %-17s in: %s | out: %s", d.name, edges.empty() ? "-" : edges.c_str(), outs.empty() ? "-" : outs.c_str());
    }
    for (const auto& [res, ph] : writer)
        if (!read_somewhere.count(res))
            Msg("~ ng graph: '%s' (last written by %s) is never read by a declared phase", res.c_str(), ph.c_str());
    // время жизни: от первой записи до последнего чтения (номера узлов по порядку кадра); основа для алиасинга (NG1b+)
    Msg("* ng graph: resource lifetimes (first write .. last use, node index)");
    for (const auto& [res, sp] : span)
        Msg("*   %-14s %2u .. %2u", res.c_str(), sp.first, sp.second);
    Msg("* ng graph: %u problem(s)", problems);
}

void frame_begin()
{
    if (ps_ng_graph == 1)
    {
        dump_graph();
        ps_ng_graph = 0;
    }
    else if (ps_ng_graph == 2)
    {
        std::lock_guard lock(g_mu);
        g_order.clear();
        g_bound.clear();
        g_main_thread = std::this_thread::get_id();
        g_trace = true;
    }
}

void phase_enter(pcstr name)
{
    if (!g_trace)
        return;
    t_phase = name;
    std::lock_guard lock(g_mu);
    g_order.emplace_back(name);
}

void phase_exit()
{
    if (g_trace)
        t_phase = nullptr;
}

void note_rt(const void* rtv)
{
    if (!rtv)
        return;
    std::lock_guard lock(g_mu);
    g_bound[bucket()].insert(rtv);
}

void note_zb(const void* dsv)
{
    note_rt(dsv);
}

void frame_end()
{
    if (!g_trace)
        return;
    g_trace = false;
    ps_ng_graph = 0;
    t_phase = nullptr;

    // указатель вида -> имя цели (по реестру целей менеджера ресурсов)
    std::map<const void*, std::string> names;
    for (const auto& [key, rt] : RImplementation.Resources->rtargets())
    {
        if (!rt)
            continue;
        const std::string n = rt->cName.c_str() ? rt->cName.c_str() : key;
        if (rt->pRT)
            names[rt->pRT] = n;
        for (auto* z : rt->pZRT)
            if (z)
                names[z] = n;
        if (rt->dsv_all)
            names[rt->dsv_all] = n;
    }

    std::lock_guard lock(g_mu);
    Msg("* ng graph check: %u phases ran; bound render targets / depth per phase (declared outputs: *)", u32(g_order.size()));
    u32 diffs = 0;
    auto report = [&](const std::string& phase)
    {
        const auto it = g_bound.find(phase);
        std::set<std::string> logical, raw_unknown;
        if (it != g_bound.end())
            for (const void* p : it->second)
            {
                const auto n = names.find(p);
                if (n == names.end())
                {
                    raw_unknown.insert("<unnamed view>");
                    continue;
                }
                const std::string l = logical_of(n->second);
                if (l.empty())
                    raw_unknown.insert(n->second);
                else
                    logical.insert(l);
            }
        const Decl* d = find_decl(phase.c_str());
        std::set<std::string> extra, missing;
        for (const std::string& l : logical)
        {
            if (!d || !(contains(d->out, std::size(d->out), l.c_str()) || contains(d->bind, std::size(d->bind), l.c_str())))
                extra.insert(l);
        }
        if (d)
            for (pcstr o : d->out)
            {
                if (!o)
                    break;
                if (has_rt(o) && !logical.count(o))
                    missing.insert(o);
            }
        std::string b, e, m, u;
        join(b, logical);
        join(e, extra);
        join(m, missing);
        join(u, raw_unknown);
        // расхождение - только привязка вне описания; «declared, not bound» - справка (очистки, compute, UAV)
        const bool diff = (d && !extra.empty()) || (!d && !logical.empty());
        if (diff)
            ++diffs;
        Msg("%s ng graph: %-17s bound: %s%s | undeclared: %s | declared, not bound: %s | other: %s", diff ? "!" : "*",
            phase.c_str(), b.c_str(), d ? "" : " (no declaration)", e.c_str(), m.c_str(), u.c_str());
    };
    for (const std::string& phase : g_order)
        report(phase);
    if (g_bound.count("(outside phases / worker)"))
        report("(outside phases / worker)");
    Msg("* ng graph check: %u phase(s) differ from the declaration", diffs);
    g_order.clear();
    g_bound.clear();
}
} // namespace xray::render::RENDER_NAMESPACE::ng
