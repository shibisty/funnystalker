// net378 (B3.1, doc/assets_plan.md): консольный инструмент конвейера ресурсов.
//
//   xrAssetsBuild [ключи] <папка уровня> [<папка уровня> ...]
//   xrAssetsBuild [ключи] -levels <gamedata/levels>     - все уровни в папке
//   xrAssetsBuild [ключи] -gamedata <папка> [-only a,b] - net1090: путь к gamedata (или выше), уровни ищутся сами;
//       -only - только названные уровни (через запятую)
//   xrAssetsBuild [ключи] -textures <gamedata>          - textures.b3 по gamedata/textures (net385, B3.4)
//       с правками <gamedata>/configs/b3_materials.ltx (net387); -report - textures_b3_report.html рядом:
//       кандидаты в металлы с миниатюрами и список [metal] для b3_materials.ltx
//       net388: нет b3_materials.ltx - пишется заготовка; отчёт сохраняет весь файл (прежние [dielectric] и
//       [material] сохраняются, [metal] - по флажкам)
//   net390: -report с уровнями - level_b3_trees.html рядом с level.b3: маски тени деревьев (исходник против
//       прокси на ЦП) и сводка в консоль
//   xrAssetsBuild [ключи] -meshes <gamedata>            - net392 (B3.5): meshes.b3 - прокси частей моделей
//       gamedata/meshes (ошибка по маске тени); -report - meshes_b3_report.html рядом
//   xrAssetsBuild [ключи] -all <gamedata>               - net393 (B3.6): всё по порядку - textures.b3, все уровни
//       gamedata/levels, meshes.b3 (с -report - все отчёты)
//   xrAssetsBuild -check <gamedata>                     - net393: сверка всех .b3 с исходниками без записи;
//       код возврата 1 и команда пересборки, если что-то устарело
//
// Ключи: -error <м> (0.05) - ошибка прокси; -lock_border - не двигать края видимых; -threads <n>;
// net881 (GD1): -no_clusters - без кластеров статики (чанки 6, 9-11);
// net948 (FP5.1): -no_lods - без LOD статики (чанки 12, 13);
// net386: в level.b3 - ещё материалы шейдеров уровня по <gamedata>/textures/textures.b3 (собрать его
// раньше: -textures), без него - по исходным .dds.
// -dry - не писать level.b3 / textures.b3 (только цифры); -mip <сторона> (64) - по какому мипу
// считать текстуры. Пишет level.b3 рядом с level.geom и проверяет его
// (чтение и сверка с уровнем). Код возврата: 0 - все уровни собраны, 1 - были ошибки.
//
// SDK (sdk-python) зовёт этот же exe; редактор в игре позже возьмёт библиотеку xrAssets напрямую.
#include "Tools/xrAssets/LevelB3.h"
#include "Tools/xrAssets/Displace.h"
#include "Tools/xrAssets/Bake.h"
#include "Engine/xrCompute/Compute.hpp" // net1366 (C1)
#include "Tools/xrAssets/VgFile.h"
#include "Tools/xrAssets/VgPaged.h" // net1095
#include "Tools/xrAssets/Proxy.h" // net1078
#include "Tools/xrAssets/LevelMaterials.h"
#include "Tools/xrAssets/MaterialOverrides.h"
#include "Tools/xrAssets/ImageOut.h"
#include "Tools/xrAssets/ShadowMask.h" // net390
#include "Tools/xrAssets/MeshesB3.h"   // net392
#include "Tools/xrAssets/TexturesB3.h"

#include <algorithm>
#include <array>
#include <set>
#include <cctype>
#include <cmath>
#include <iterator>
#include <map>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <cfloat>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace xray::assets;

// net1359 (C0 xrCompute): время этапов сборки - для таблицы кандидатов на вынос вычислений. Печатается при выходе.
namespace stage_log
{
using clock = std::chrono::steady_clock;
struct Entry
{
    std::string name;
    double sec;
};
inline std::vector<Entry>& entries()
{
    static std::vector<Entry> e;
    return e;
}
inline clock::time_point& last()
{
    static clock::time_point t = clock::now();
    return t;
}
inline void reset() { last() = clock::now(); }
inline void lap(const std::string& name)
{
    const auto n = clock::now();
    entries().push_back({ name, std::chrono::duration<double>(n - last()).count() });
    last() = n;
}
struct Printer
{
    ~Printer()
    {
        if (entries().empty())
            return;
        double total = 0;
        for (const Entry& e : entries())
            total += e.sec;
        std::printf("\n* stage times (net1359), total %.1f s\n", total);
        for (const Entry& e : entries())
            std::printf("    %8.2f s  %5.1f%%  %s\n", e.sec, total > 0 ? 100.0 * e.sec / total : 0.0, e.name.c_str());
    }
};
inline Printer printer;
} // namespace stage_log

namespace
{
bool read_file(const fs::path& path, std::vector<u8>& out)
{
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f)
        return false;
    out.resize(size_t(f.tellg()));
    f.seekg(0);
    return bool(f.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size())));
}

const char* type_name(u8 t)
{
    switch (t)
    {
    case VT_NORMAL: return "normal";
    case VT_PROGRESSIVE: return "progressive";
    case VT_TREE_ST: return "tree_st";
    case VT_TREE_PM: return "tree_pm";
    default: return "other";
    }
}

double percent(u64 part, u64 whole) { return whole ? 100.0 * double(part) / double(whole) : 0.0; }

// net386 (B3.4.2): textures.b3 рядом с уровнем - <gamedata>/textures по <gamedata>/levels/<уровень>;
// читается один раз на папку. nullptr - файла нет: материалы считаются по исходникам.
const TexturesB3* textures_for_level(const fs::path& level_dir)
{
    static std::map<std::string, std::unique_ptr<TexturesB3>> cache;
    const fs::path file = level_dir.parent_path().parent_path() / "textures" / "textures.b3";
    auto [it, added] = cache.emplace(file.string(), nullptr);
    if (added)
    {
        std::vector<u8> bytes;
        std::string error;
        auto t = std::make_unique<TexturesB3>();
        if (!read_file(file, bytes))
            std::printf("  (no %s - materials from source textures)\n", file.string().c_str());
        else if (!read_textures_b3({ bytes.data(), bytes.size() }, *t, error))
            std::printf("! %s: %s - materials from source textures\n", file.string().c_str(), error.c_str());
        else
            it->second = std::move(t);
    }
    return it->second.get();
}

ReadFile file_reader(const fs::path& root)
{
    return [root](const std::string& relative, std::vector<u8>& bytes) {
        std::string generic = relative;
        std::replace(generic.begin(), generic.end(), '\\', '/');
        return read_file(root / generic, bytes);
    };
}

std::string html_escape(const std::string& s); // ниже, у отчёта textures.b3

// net390 (B3.3.2): маски тени деревьев - исходник против прокси на ЦП, отчёт level_b3_trees.html.
struct TreeMaskRow
{
    const B3TreeProxy* r{};
    std::string texture, engine;
    bool baseline{};             // листва: упрощение 5 см для сравнения (в level.b3 не пишется)
    u32 proxy_tris{};
    MaskDiff diff[3]{};
    std::string image[3];        // data: PNG, разница масок
    float worst() const { return std::max({ diff[0].soft, diff[1].soft, diff[2].soft }); }
};

const AlphaMap* tree_alpha(const ReadFile& read_textures, const std::string& texture,
    std::map<std::string, std::unique_ptr<AlphaMap>>& cache)
{
    auto [it, fresh] = cache.try_emplace(texture);
    if (fresh)
    {
        std::vector<u8> dds, rgba;
        DdsInfo info;
        DdsMip mip;
        std::string error;
        if (read_textures(texture + ".dds", dds) && parse_dds({ dds.data(), dds.size() }, info, error) &&
            dds_mip({ dds.data(), dds.size() }, info, dds_pick_mip(info, 256), mip) && decode_mip(info, mip, rgba, error))
            it->second = std::make_unique<AlphaMap>(alpha_from_rgba(mip.width, mip.height, rgba));
    }
    return it->second.get();
}

std::vector<TreeMaskRow> tree_masks(const Level& level, const Geometry& geom, const LevelB3& b3,
    const ReadFile& read_textures, const ProxyOptions& proxy, u32 resolution)
{
    std::map<std::string, std::unique_ptr<AlphaMap>> alpha_cache;
    const auto directions = sun_directions();
    std::vector<TreeMaskRow> rows;
    for (const B3TreeProxy& r : b3.trees)
    {
        TreeMaskRow row;
        row.r = &r;
        const ShaderString ss = split_shader_string(level.shaders[r.shader]);
        row.texture = ss.texture;
        row.engine = ss.engine;
        const GeomWindow w{ r.vb, r.vbase, r.vcount, r.ib, r.ibase, r.icount, true };
        const VertexBuffer& vb = geom.vb[r.vb];
        const std::vector<u16>& ib = geom.ib[r.ib];
        std::vector<u16> baseline;
        const u16* proxy_indices = nullptr;
        u32 proxy_count = 0;
        if (r.index_count && !(r.flags & B3TP_OWN_VERTICES))
        {
            proxy_indices = b3.tree_indices.data() + r.index_offset;
            proxy_count = r.index_count;
        }
        else if (r.kind == B3TK_LEAF && !r.index_count)
        {
            ProxyOptions po = proxy;
            po.error = proxy.error / std::max(r.max_scale, 1e-3f);
            ProxyResult pr;
            if (build_proxy(vb, ib, w, po, pr))
                baseline = std::move(pr.indices);
            proxy_indices = baseline.data();
            proxy_count = u32(baseline.size());
            row.baseline = true;
        }
        else
            continue; // свои вершины (B3TP_OWN_VERTICES) - пока не бывает
        row.proxy_tris = proxy_count / 3;
        MaskMesh source = tree_mask_mesh(vb, ib, w, nullptr, 0);
        MaskMesh proxied = tree_mask_mesh(vb, ib, w, proxy_indices, proxy_count);
        if (r.kind == B3TK_LEAF)
            source.alpha = proxied.alpha = tree_alpha(read_textures, row.texture, alpha_cache);
        for (size_t k = 0; k < directions.size() && k < 3; ++k)
        {
            const MaskFrame f = mask_frame(source, directions[k].data(), resolution);
            std::vector<u8> ms, mp;
            rasterize_mask(f, source, ms);
            rasterize_mask(f, proxied, mp);
            row.diff[k] = compare_masks(f, ms, mp, std::max(1u, resolution / 32));
            // 0 - нет тени, 1 - у обоих, 2 - только у исходника (тень пропала), 3 - только у прокси (лишняя)
            std::vector<u8> px(ms.size());
            for (size_t i = 0; i < px.size(); ++i)
                px[i] = u8(ms[i] && mp[i] ? 1 : ms[i] ? 2 : mp[i] ? 3 : 0);
            row.image[k] = "data:image/png;base64," +
                base64(encode_png_indexed(f.width, f.height, px.data(), { 0xF4F4F0, 0x5A5A5A, 0xD0402A, 0x2A6AD0 }));
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

void write_tree_report(const fs::path& out, const std::string& level_name, const std::vector<TreeMaskRow>& rows)
{
    static const char* kinds[] = { "ствол", "листва", "непрозрачное" };
    std::vector<const TreeMaskRow*> order;
    for (const TreeMaskRow& r : rows)
        order.push_back(&r);
    std::sort(order.begin(), order.end(), [](const TreeMaskRow* a, const TreeMaskRow* b) {
        return a->r->kind != b->r->kind ? a->r->kind < b->r->kind : a->worst() > b->worst();
    });
    std::string h = "<!doctype html><html lang=\"ru\"><head><meta charset=\"utf-8\"><title>" + level_name +
        ": тени деревьев</title><style>body{font:14px/1.4 system-ui,sans-serif;margin:16px;background:#f4f4f2;"
        "color:#222}table{border-collapse:collapse}td,th{padding:3px 8px;border-bottom:1px solid #ddd;"
        "text-align:left;vertical-align:top}th{position:sticky;top:0;background:#e8e8e4}.num{font-variant-numeric:"
        "tabular-nums;text-align:right}img{width:150px;height:150px;object-fit:contain;background:#fff;"
        "image-rendering:pixelated}.k{display:inline-block;width:12px;height:12px;vertical-align:middle}"
        ".bad{color:#b02a1a;font-weight:600}</style></head><body><h1>" + level_name +
        ": маски тени деревьев</h1><p>Маска - проекция сетки вдоль солнца (высота 35, 60, 85 градусов) на ЦП, "
        "листва - с альфа-тестом 200 по текстуре. <span class=\"k\" style=\"background:#5a5a5a\"></span> тень у "
        "обоих, <span class=\"k\" style=\"background:#d0402a\"></span> пропала у прокси, <span class=\"k\" "
        "style=\"background:#2a6ad0\"></span> лишняя у прокси. Мягкое расхождение - по блокам 1/32 кадра "
        "(тень размыта фильтром), жёсткое - по пикселям. Строки «упрощение 5 см» у листвы - для сравнения, "
        "в level.b3 не пишутся: крона в тенях - исходник (карточка - уже минимум, assets_plan §B3.3).</p>"
        "<table><tr><th>сетка</th><th>вид</th>"
        "<th class=\"num\">экз.</th><th class=\"num\">треуг.</th><th class=\"num\">прокси</th>"
        "<th class=\"num\">мягкое, %</th><th class=\"num\">жёсткое, %</th><th class=\"num\">покрытие, %</th>"
        "<th>35°</th><th>60°</th><th>85°</th></tr>";
    for (const TreeMaskRow* r : order)
    {
        char nums[512];
        const auto pct = [](float a, float b, float c) {
            char s[64];
            std::snprintf(s, sizeof(s), "%.1f / %.1f / %.1f", 100 * a, 100 * b, 100 * c);
            return std::string(s);
        };
        std::snprintf(nums, sizeof(nums), "<td class=\"num\">%u</td><td class=\"num\">%u</td><td class=\"num\">%u</td>",
            r->r->instances, r->r->icount / 3, r->proxy_tris);
        h += "<tr><td>" + html_escape(r->texture) + "<br><small>" + html_escape(r->engine) + "</small></td><td>" +
            (r->r->kind < 3 ? kinds[r->r->kind] : "?") + (r->baseline ? "<br><small>упрощение 5 см</small>" : "") +
            "</td>" + nums + "<td class=\"num" + (r->worst() > 0.1f ? " bad" : "") + "\">" +
            pct(r->diff[0].soft, r->diff[1].soft, r->diff[2].soft) + "</td><td class=\"num\">" +
            pct(r->diff[0].hard, r->diff[1].hard, r->diff[2].hard) + "</td><td class=\"num\">" +
            pct(r->diff[0].coverage, r->diff[1].coverage, r->diff[2].coverage) + "</td>";
        for (const std::string& img : r->image)
            h += "<td><img src=\"" + img + "\" alt=\"\"></td>";
        h += "</tr>";
    }
    h += "</table></body></html>";
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(h.data(), std::streamsize(h.size())))
        std::printf("! can't write %s\n", out.string().c_str());
    else
        std::printf("  report %s (%.1f MB)\n", out.string().c_str(), double(h.size()) / 1048576.0);
}

// Сводка в консоль: по виду - среднее мягкое расхождение с весом экземпляров и худшая сетка.
void print_tree_masks(const std::vector<TreeMaskRow>& rows)
{
    static const char* kinds[] = { "trunk", "leaf", "opaque" };
    for (u8 kind = 0; kind < 3; ++kind)
    {
        double sum = 0, weight = 0;
        const TreeMaskRow* worst = nullptr;
        bool baseline = false;
        for (const TreeMaskRow& r : rows)
            if (r.r->kind == kind)
            {
                const float s = (r.diff[0].soft + r.diff[1].soft + r.diff[2].soft) / 3.f;
                sum += s * r.r->instances;
                weight += r.r->instances;
                baseline = baseline || r.baseline;
                if (!worst || r.worst() > worst->worst())
                    worst = &r;
            }
        if (worst)
            std::printf("    shadow mask %-6s soft %.1f%% (by instances), worst %.1f%% %s%s\n", kinds[kind],
                100.0 * sum / weight, 100.0 * worst->worst(), worst->texture.c_str(),
                baseline ? " - simplify 5 cm for comparison, not written" : "");
    }
}

// net1078 (VG0): перепись запекания тесселяции в сетку - только цифры, ничего не пишет.
bool vg0_one(const fs::path& dir, float edge_m, float relief_min_m)
{
    const std::string name = dir.filename().string();
    std::vector<u8> level_bytes, geom_bytes;
    if (!read_file(dir / "level", level_bytes) || !read_file(dir / "level.geom", geom_bytes))
    {
        std::printf("! %s: no level / level.geom\n", name.c_str());
        return false;
    }
    std::string error;
    Level level;
    Geometry geom;
    if (!parse_level({ level_bytes.data(), level_bytes.size() }, level, error) ||
        !parse_geometry({ geom_bytes.data(), geom_bytes.size() }, geom, error))
    {
        std::printf("! %s: %s\n", name.c_str(), error.c_str());
        return false;
    }
    const fs::path gamedata = dir.parent_path().parent_path();
    VgOptions o;
    o.edge_m = edge_m;
    o.relief_min_m = relief_min_m;
    const VgStats st = vg_census(level, geom, file_reader(gamedata / "textures"), file_reader(dir),
        file_reader(gamedata / "configs"), o);
    const auto row = [](const char* what, const VgBucket& b) {
        std::printf("    %-34s %6u visuals %10llu tris -> %11llu tris  %8.1f MB\n", what, b.visuals,
            (unsigned long long)b.src_tris, (unsigned long long)b.dense_tris, vg_bytes(b.dense_tris) / (1024.0 * 1024.0));
    };
    std::printf("* %s: bake census, edge %.0f cm, relief >= %.1f mm (%.2f s, %u bump textures without height map)\n",
        name.c_str(), 100.f * edge_m, 1000.f * relief_min_m, st.seconds, st.missing_height);
    row("opaque, bump height, relief", st.relief);
    row("opaque, bump height, flat", st.flat);
    row("opaque, no height (Phong only)", st.no_height);
    row("terrain (height field, separate)", st.terrain);
    row("other classes", st.other);
    VgBucket all{};
    for (const VgBucket* b : { &st.relief, &st.flat, &st.no_height, &st.terrain, &st.other })
    {
        all.visuals += b->visuals;
        all.src_tris += b->src_tris;
        all.dense_tris += b->dense_tris;
    }
    row("total", all);
    static const char* bin_names[VgStats::bins] = { "<2 mm", "2-5 mm", "5-10 mm", "1-2 cm", "2-5 cm", "cap" };
    for (int b = 0; b < VgStats::bins; ++b)
        std::printf("      local relief %-8s %10llu tris -> %11llu tris\n", bin_names[b], (unsigned long long)st.bin_src[b],
            (unsigned long long)st.bin_dense[b]);
    int shown = 0;
    for (const VgTexture& t : st.textures)
    {
        if (!t.relief || shown++ >= 12)
            continue;
        std::printf("      %-44s %-8s depth %.2f spread %.2f disp<=%.1f cm  %6u vis %9llu -> %10llu tris\n",
            t.texture.c_str(), t.cls.c_str(), t.depth, t.spread, 100.f * t.max_disp_m, t.b.visuals,
            (unsigned long long)t.b.src_tris, (unsigned long long)t.b.dense_tris);
    }
    return true;
}

// net1081 (VG1b): сухой прогон запекания - считает сетку, проверяет, ничего не пишет (кроме -vg_obj).
// net1366: потоков запекания (0 - по числу ядер; 1 - последовательно, эталон для сверки файла)
unsigned g_threads = 0;

bool vg_bake_one(const fs::path& dir, float edge_m, float relief_min_m, const fs::path& obj_path, bool write,
    const std::string& out_suffix, bool no_dag)
{
    const std::string name = dir.filename().string();
    std::vector<u8> level_bytes, geom_bytes;
    if (!read_file(dir / "level", level_bytes) || !read_file(dir / "level.geom", geom_bytes))
    {
        std::printf("! %s: no level / level.geom\n", name.c_str());
        return false;
    }
    std::string error;
    Level level;
    Geometry geom;
    if (!parse_level({ level_bytes.data(), level_bytes.size() }, level, error) ||
        !parse_geometry({ geom_bytes.data(), geom_bytes.size() }, geom, error))
    {
        std::printf("! %s: %s\n", name.c_str(), error.c_str());
        return false;
    }
    const fs::path gamedata = dir.parent_path().parent_path();
    BakeOptions bo;
    bo.vg.edge_m = edge_m;
    bo.vg.relief_min_m = relief_min_m;
    const VgMaterials mats = vg_load_materials(level, file_reader(gamedata / "textures"), file_reader(dir),
        file_reader(gamedata / "configs"), bo.vg);
    const auto t0 = std::chrono::steady_clock::now();
    u64 src = 0, dense = 0, vertices = 0, visuals = 0, baked_visuals = 0, bad_idx = 0;
    BakeChecks sum;
    BakedVisual biggest;
    LevelVg vg;
    u64 over_limit = 0;
    // net1366 (C1, xrCompute): bake_visual - чистая функция окна (без общего состояния), поэтому окна запекаются кусками
    // параллельно на ЦП-пути xrCompute, а результат разбирается строго по порядку - файл тот же бит в бит при любом
    // числе потоков (проверка: -threads 1 против авто, сравнить level.vg_<имя>).
    struct BakeJob
    {
        const Visual* v;
        GeomWindow w;
        const VgSlot* slot;
    };
    std::vector<BakeJob> bake_jobs;
    for (const Visual& v : level.visuals)
    {
        if (v.type != VT_NORMAL && v.type != VT_PROGRESSIVE)
            continue;
        SourceWindow sw;
        if (!source_window(v, geom, nullptr, sw) || !sw.window.valid || v.shader >= mats.slots.size())
            continue;
        const VgSlot& slot = mats.slots[v.shader];
        if (slot.cls != B3M_OPAQUE || !slot.opaque_bump)
            continue;
        bake_jobs.push_back({ &v, sw.window, &slot });
    }
    xr::compute::CpuCompute bake_cpu(g_threads);
    const size_t bake_chunk = std::max<size_t>(16, 8u * bake_cpu.concurrency()); // окон за раз: предел памяти результатов
    std::vector<BakedVisual> baked(bake_chunk);
    std::vector<u8> baked_ok(bake_chunk);
    std::vector<LevelVg> locals(write ? bake_chunk : 0); // net1367: запись vg, собранная в потоке (vg_add_visual в пустой LevelVg)
    std::vector<u8> local_ok(bake_chunk);
    double sec_parallel = 0.0, sec_merge = 0.0;
    const auto now = [] { return std::chrono::steady_clock::now(); };
    for (size_t base = 0; base < bake_jobs.size(); base += bake_chunk)
    {
        const size_t n = std::min(bake_chunk, bake_jobs.size() - base);
        const auto tp = now();
        bake_cpu.run(n, 1, [&](size_t b, size_t e) {
            for (size_t k = b; k < e; ++k)
            {
                const BakeJob& j = bake_jobs[base + k];
                baked_ok[k] = bake_visual(geom.vb[j.w.vb], geom.ib[j.w.ib], j.w, *j.slot, bo, baked[k]) ? 1 : 0;
                local_ok[k] = 0;
                if (write && baked_ok[k])
                {
                    locals[k] = LevelVg{};
                    VgVisual proto{};
                    proto.visual = j.v->index;
                    proto.vb = j.w.vb;
                    proto.hash = window_hash(geom.vb[j.w.vb], geom.ib[j.w.ib], j.w);
                    proto.src_triangles = u32(baked[k].src_tris);
                    proto.shader = j.v->shader;
                    proto.type = j.v->type;
                    local_ok[k] = vg_add_visual(locals[k], baked[k], geom.vb[j.w.vb].position_offset, proto, !no_dag) ? 1 : 0;
                }
            }
        });
        const auto tm = now();
        sec_parallel += std::chrono::duration<double>(tm - tp).count();
        for (size_t k = 0; k < n; ++k)
        {
            const BakeJob& j = bake_jobs[base + k];
            const Visual& v = *j.v;
            const GeomWindow& w = j.w;
            BakedVisual& bv = baked[k];
            ++visuals;
            if (!baked_ok[k])
            {
                ++bad_idx;
                continue;
            }
            src += bv.src_tris;
            dense += bv.indices.size() / 3;
            vertices += bv.vertices.size() / std::max(bv.stride, 1u);
            for (u32 i : bv.indices)
                if (u64(i) * bv.stride >= bv.vertices.size())
                {
                    ++bad_idx;
                    break;
                }
            if (bv.checks.subdivided)
                ++baked_visuals;
            sum.subdivided += bv.checks.subdivided;
            sum.copied += bv.checks.copied;
            sum.flipped += bv.checks.flipped;
            sum.non_finite += bv.checks.non_finite;
            sum.max_area_err = std::max(sum.max_area_err, bv.checks.max_area_err);
            sum.max_disp = std::max(sum.max_disp, bv.checks.max_disp);
            if (write)
            {
                (void)v;
                (void)w;
                if (!local_ok[k] || !vg_append_local(vg, locals[k]))
                    ++over_limit;
                locals[k] = LevelVg{};
            }
            if (bv.indices.size() > biggest.indices.size() && bv.indices.size() < 3000000)
                biggest = std::move(bv);
        }
        sec_merge += std::chrono::duration<double>(now() - tm).count();
    }
    std::printf("    bake threads: parallel part %.1f s, ordered merge %.1f s\n", sec_parallel, sec_merge);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("* %s: bake %s, edge %.1f cm, relief >= %.1f mm (%.1f s, %u thread(s))\n", name.c_str(), write ? "write" : "dry run", 100.f * edge_m,
        1000.f * relief_min_m, sec, bake_cpu.concurrency());
    std::printf("    %llu visuals (%llu split): %llu tris -> %llu tris, %llu vertices, %.1f MB\n",
        (unsigned long long)visuals, (unsigned long long)baked_visuals, (unsigned long long)src,
        (unsigned long long)dense, (unsigned long long)vertices, vg_bytes(dense) / (1024.0 * 1024.0));
    std::printf("    split %llu tris, kept %llu; flipped %llu, non-finite %llu, bad indices %llu; "
                "max area error %.2e, max displacement %.2f cm\n",
        (unsigned long long)sum.subdivided, (unsigned long long)sum.copied, (unsigned long long)sum.flipped,
        (unsigned long long)sum.non_finite, (unsigned long long)bad_idx, sum.max_area_err, 100.f * sum.max_disp);
    if (write)
    {
        VgHeader& h = vg.header;
        h.magic = vg_magic;
        h.version = vg_version;
        h.formula_version = vg_formula_version;
        h.visuals = u32(vg.visuals.size());
        h.edge_cm = 100.f * edge_m;
        h.relief_min_cm = 100.f * relief_min_m;
        h.min_edge_texels = bo.vg.min_edge_texels;
        h.cap_cm = 100.f * bo.vg.cap_m;
        h.scale = bo.vg.scale;
        h.gain = bo.vg.gain;
        h.max_factor = bo.vg.max_factor;
        h.size_level = level_bytes.size();
        h.size_geom = geom_bytes.size();
        h.src_triangles = src;
        h.triangles = dense;
        {
            u32 max_span = 0, rec_over = 0;
            u64 over = 0;
            vg_span_stats(vg, max_span, over, rec_over);
            std::printf("    cluster vertex span: max %u, %llu clusters >= 65536 (%u records)\n", max_span, (unsigned long long)over, rec_over);
        }
        std::string verr;
        const bool ok = over_limit == 0 && verify_level_vg(vg, verr);
        u64 leaves = 0, roots = 0, root_tris = 0;
        u32 max_level = 0;
        for (size_t k = 0; k < vg.dag.size(); ++k)
        {
            const VgClusterDag& d = vg.dag[k];
            leaves += d.level == 0;
            if (d.parent_error == FLT_MAX)
            {
                ++roots;
                root_tris += vg.clusters[k].triangle_count;
            }
            max_level = std::max(max_level, d.level);
        }
        if (!vg.dag.empty())
            std::printf("    DAG roots hold %llu tris (%.2f %% of baked)\n", (unsigned long long)root_tris,
                dense ? 100.0 * root_tris / dense : 0.0);
        std::printf("    clusters %zu (%llu leaves, %.1f tris avg), DAG levels %u, roots %llu, verify before write: %s\n",
            vg.clusters.size(), (unsigned long long)leaves, leaves ? double(dense) / leaves : 0.0, max_level,
            (unsigned long long)roots, ok ? "ok" : verr.empty() ? "pool over 4 GB" : verr.c_str());
        if (!ok)
            return false;
        const fs::path file = dir / (out_suffix.empty() ? "level.vg" : "level.vg_" + out_suffix);
        if (obj_path.empty()) // исходники больше не нужны: запись и чтение обратно требуют памяти (в VM ~4 ГБ)
        {
            level_bytes = {};
            geom_bytes = {};
            geom = Geometry{};
            level = Level{};
        }
        // net1095 (VG5): файл версии 2 - страницы групп DAG; сверка по содержимому вершин (digest) - при чтении обратно
        PagedStats pst;
        std::string werr;
        if (!write_level_vg_paged_file(vg, file.string().c_str(), pst, werr))
        {
            std::printf("! %s: write failed: %s\n", file.string().c_str(), werr.c_str());
            return false;
        }
        vg = LevelVg{}; // память: дальше сверка только с диска
        biggest = BakedVisual{};
        std::error_code ec;
        std::printf("    pages %u (%u root, %.1f MB resident roots), groups %u, max page %.1f KB / %u vertices / %u indices\n", pst.pages,
            pst.root_pages, double(pst.root_bytes) / (1024.0 * 1024.0), pst.groups, double(pst.max_page_bytes) / 1024.0,
            pst.max_page_vertices, pst.max_page_indices);
        if (fs::file_size(file, ec) > (300ull << 20)) // чтение обратно в этом же процессе не умещается в память VM
        {
            std::printf("    wrote %s: %.1f MB; verify with -vg_check\n", file.string().c_str(), double(fs::file_size(file, ec)) / (1024.0 * 1024.0));
            return true;
        }
        std::vector<u8> back;
        LevelVgPaged rd;
        std::string rerr;
        if (!read_file(file, back) || !read_level_vg_paged({ back.data(), back.size() }, rd, rerr) || !verify_level_vg_paged(rd, rerr))
        {
            std::printf("! %s: read-back check failed: %s\n", file.string().c_str(), rerr.c_str());
            return false;
        }
        std::printf("    wrote %s: %.1f MB, read back and verified\n", file.string().c_str(), back.size() / (1024.0 * 1024.0));
    }
    if (!obj_path.empty() && !biggest.indices.empty())
    {
        if (FILE* f = std::fopen(obj_path.string().c_str(), "w"))
        {
            // позиция - первые 12 байт вершины не гарантированы: берём смещение из объявления
            u32 off = 0;
            for (const Visual& v : level.visuals)
            {
                SourceWindow sw;
                if (source_window(v, geom, nullptr, sw) && sw.window.valid)
                {
                    off = geom.vb[sw.window.vb].position_offset;
                    break;
                }
            }
            const size_t n = biggest.vertices.size() / biggest.stride;
            for (size_t i = 0; i < n; ++i)
            {
                float p[3];
                std::memcpy(p, biggest.vertices.data() + i * biggest.stride + off, 12);
                std::fprintf(f, "v %f %f %f\n", p[0], p[1], p[2]);
            }
            for (size_t i = 0; i + 2 < biggest.indices.size(); i += 3)
                std::fprintf(f, "f %u %u %u\n", biggest.indices[i] + 1, biggest.indices[i + 1] + 1, biggest.indices[i + 2] + 1);
            std::fclose(f);
            std::printf("    OBJ (%zu tris): %s\n", biggest.indices.size() / 3, obj_path.string().c_str());
        }
    }
    return bad_idx == 0 && sum.flipped == 0 && sum.non_finite == 0;
}

bool build_one(const fs::path& dir, const BuildOptions& options, unsigned max_side, bool dry, bool report)
{
    const std::string name = dir.filename().string();
    stage_log::reset();
    std::vector<u8> level_bytes, geom_bytes, geomx_bytes;
    if (!read_file(dir / "level", level_bytes) || !read_file(dir / "level.geom", geom_bytes))
    {
        std::printf("! %s: no level / level.geom\n", name.c_str());
        return false;
    }
    const bool has_fast = read_file(dir / "level.geomx", geomx_bytes);
    stage_log::lap("[" + name + "] read level, level.geom, level.geomx");

    std::string error;
    Level level;
    Geometry geom, geomx;
    if (!parse_level({ level_bytes.data(), level_bytes.size() }, level, error) ||
        !parse_geometry({ geom_bytes.data(), geom_bytes.size() }, geom, error) ||
        (has_fast && !parse_geometry({ geomx_bytes.data(), geomx_bytes.size() }, geomx, error)))
    {
        std::printf("! %s: %s\n", name.c_str(), error.c_str());
        return false;
    }

    BuildStats st;
    stage_log::lap("[" + name + "] parse level and geometry");
    LevelB3 b3 = build_level_b3(level, geom, has_fast ? &geomx : nullptr, level_bytes.size(), geom_bytes.size(),
        geomx_bytes.size(), options, st);
    stage_log::lap("[" + name + "] build_level_b3 (proxy, clusters, LODs)");
    std::printf("* %s: %u visuals, proxy for %u (failed %u): %llu -> %llu tris (%.1f%%), max error %.3f m, %.2f s\n",
        name.c_str(), st.visuals, st.proxied, st.failed, (unsigned long long)st.tris,
        (unsigned long long)st.proxy_tris, percent(st.proxy_tris, st.tris), st.max_error, st.seconds);
    for (const auto& [type, t] : st.by_type)
        std::printf("    %-12s %6u visuals  %9llu -> %9llu tris (%.1f%%)\n", type_name(type), t.visuals,
            (unsigned long long)t.tris, (unsigned long long)t.proxy_tris, percent(t.proxy_tris, t.tris));
    // net389 (B3.3): деревья - по уникальным сеткам, треугольники с учётом экземпляров
    static const char* tree_kinds[] = { "trunk", "leaf", "opaque" };
    u64 tree_tris = 0, tree_proxy = 0;
    for (const auto& [kind, t] : st.trees)
    {
        tree_tris += t.tris;
        tree_proxy += t.proxy_tris;
        char shadow[160] = "";
        if (kind != B3TK_LEAF) // net390: подбор ошибки по маске тени
            std::snprintf(shadow, sizeof(shadow), ", shadow mask: refined %u, rejected %u, max diff %.1f%%", t.refined,
                t.rejected, 100.f * t.max_shadow_diff);
        std::printf("    tree %-7s %4u meshes %5u inst %9llu -> %9llu tris (%.1f%%)%s\n",
            kind < std::size(tree_kinds) ? tree_kinds[kind] : "?", t.meshes, t.instances, (unsigned long long)t.tris,
            (unsigned long long)t.proxy_tris, percent(t.proxy_tris, t.tris),
            kind == B3TK_LEAF ? ", as is (cards are minimal, net391)" : shadow);
    }
    if (tree_tris)
        std::printf("    trees in shadows: %llu -> %llu tris (%.1f%%)\n", (unsigned long long)tree_tris,
            (unsigned long long)tree_proxy, percent(tree_proxy, tree_tris));
    if (st.cluster_visuals || st.cluster_failed) // net881 (GD1)
        std::printf("    clusters: %u visuals, %u clusters, %llu tris, fill %.1f tris / %.1f verts per cluster "
                    "(of %u / %u), failed %u\n",
            st.cluster_visuals, st.clusters, (unsigned long long)st.cluster_tris,
            st.clusters ? double(st.cluster_tris) / st.clusters : 0.0,
            st.clusters ? double(st.cluster_verts) / st.clusters : 0.0, b3_cluster_max_triangles,
            b3_cluster_max_vertices, st.cluster_failed);
    if (st.lod_visuals) // net948 (FP5.1)
        std::printf("    lods: %u visuals, %llu tris -> %llu / %llu / %llu (%.1f%% / %.1f%% / %.1f%%; errors 5 / 15 / 40 cm)\n",
            st.lod_visuals, (unsigned long long)st.lod_tris_src, (unsigned long long)st.lod_tris[0],
            (unsigned long long)st.lod_tris[1], (unsigned long long)st.lod_tris[2], percent(st.lod_tris[0], st.lod_tris_src),
            percent(st.lod_tris[1], st.lod_tris_src), percent(st.lod_tris[2], st.lod_tris_src));

    // net386 (B3.4.2): материалы строк fsL_SHADERS.
    MaterialStats ms;
    build_level_materials(level, textures_for_level(dir), file_reader(dir.parent_path().parent_path() / "textures"),
        file_reader(dir), max_side, b3, ms);
    stage_log::lap("[" + name + "] materials and texture sampling");
    static const char* classes[] = { "opaque", "aref", "foliage", "blend", "emissive", "terrain", "water", "decal",
        "glow", "lightplane", "lod", "other" };
    std::string by;
    for (const auto& [c, n] : ms.by_class)
        by += std::string(" ") + (c < std::size(classes) ? classes[c] : "?") + " " + std::to_string(n);
    std::printf("    materials %u: textures.b3 %u, source %u, level %u, missing %u |%s\n", ms.shaders, ms.from_b3,
        ms.from_source, ms.level_local, ms.missing, by.c_str());
    for (const std::string& m : ms.missing_names)
        std::printf("      no texture: %s\n", m.c_str());

    // net952 (FP6.1): карта высот и цвета земли - для дальнего плана за краем уровня
    {
        HeightmapStats hs;
        std::vector<u8> preview;
        b3.heightmap = build_level_heightmap(level, geom, file_reader(dir.parent_path().parent_path() / "textures"),
            file_reader(dir), 4.f, hs, report ? &preview : nullptr);
        stage_log::lap("[" + name + "] heightmap");
        if (!b3.heightmap.empty())
        {
            std::printf("    heightmap: %u x %u cells of %.0f m (%.0f x %.0f m), ground %.1f%%, height %.1f .. %.1f m, %u terrain tris, color %s\n",
                hs.w, hs.h, hs.cell, hs.w * hs.cell, hs.h * hs.cell, percent(hs.covered, u64(hs.w) * hs.h), hs.hmin,
                hs.hmax, hs.terrain_tris, hs.texture.empty() ? "-" : hs.texture.c_str());
            if (report && !preview.empty() && !dry)
            {
                const std::vector<u8> png = encode_png_rgba(hs.w * 2, hs.h, preview.data());
                if (FILE* fp = std::fopen((dir / "level_b3_heightmap.png").string().c_str(), "wb"))
                {
                    std::fwrite(png.data(), 1, png.size(), fp);
                    std::fclose(fp);
                }
            }
        }
        else
            std::printf("    heightmap: no terrain\n");
    }

    // Проверка: то, что записали, читается и сходится с уровнем.
    const std::vector<u8> bytes = write_level_b3(b3);
    stage_log::lap("[" + name + "] write_level_b3 (serialize)");
    LevelB3 back;
    if (!read_level_b3({ bytes.data(), bytes.size() }, back, error))
    {
        std::printf("! %s: %s\n", name.c_str(), error.c_str());
        return false;
    }
    if (const std::string bad = verify_level_b3(back, level, geom, has_fast ? &geomx : nullptr); !bad.empty())
    {
        std::printf("! %s: verify: %s\n", name.c_str(), bad.c_str());
        return false;
    }
    stage_log::lap("[" + name + "] read-back and verify");
    if (report && !back.trees.empty()) // net390
    {
        const std::vector<TreeMaskRow> rows = tree_masks(level, geom, back,
            file_reader(dir.parent_path().parent_path() / "textures"), options.proxy, 256);
        print_tree_masks(rows);
        write_tree_report(dir / "level_b3_trees.html", name, rows);
    }
    if (dry)
        return true;
    const fs::path out = dir / "level.b3";
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())))
    {
        std::printf("! %s: can't write %s\n", name.c_str(), out.string().c_str());
        return false;
    }
    std::printf("  written %s (%.1f MB)\n", out.string().c_str(), double(bytes.size()) / 1048576.0);
    return true;
}

// net387 (B3.4.3): отчёт для человека - кандидаты в металлы с миниатюрами, флажки -> список [metal].
std::string html_escape(const std::string& s)
{
    std::string r;
    for (char c : s)
        r += c == '<' ? "&lt;" : c == '>' ? "&gt;" : c == '&' ? "&amp;" : c == '"' ? "&quot;" : std::string(1, c);
    return r;
}

std::string srgb_hex(const float linear[3])
{
    char buf[8];
    int c[3];
    for (int k = 0; k < 3; ++k)
    {
        const float v = linear[k] <= 0.0031308f ? linear[k] * 12.92f : 1.055f * std::pow(linear[k], 1.f / 2.4f) - 0.055f;
        c[k] = int(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f);
    }
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c[0], c[1], c[2]);
    return buf;
}

std::string thumbnail(const ReadFile& read, const std::string& name)
{
    std::vector<u8> dds, rgba;
    DdsInfo info;
    DdsMip mip;
    std::string error;
    if (!read(name + ".dds", dds) || !parse_dds({ dds.data(), dds.size() }, info, error) ||
        !dds_mip({ dds.data(), dds.size() }, info, dds_pick_mip(info, 64), mip) || !decode_mip(info, mip, rgba, error))
        return {};
    for (size_t i = 3; i < rgba.size(); i += 4)
        rgba[i] = 255; // альфа часто не прозрачность (маска, глянец) - для оценки цвета непрозрачно
    u32 w = mip.width, h = mip.height;
    shrink_rgba(w, h, rgba, 64); // без мипов - полный размер
    return "data:image/png;base64," + base64(encode_png_rgba(w, h, rgba.data()));
}

// net388: строка для JS (внутри <script>: без "</").
std::string js_string(const std::string& s)
{
    std::string r = "\"";
    for (unsigned char c : s)
    {
        if (c == '\\' || c == '"')
            r += '\\', r += char(c);
        else if (c == '\n')
            r += "\\n";
        else if (c == '\r')
            r += "\\r";
        else if (c == '<')
            r += "\\u003c";
        else if (c < 0x20)
        {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
            r += buf;
        }
        else
            r += char(c);
    }
    return r + "\"";
}

bool write_report(const fs::path& out, const TexturesB3& b3, const ReadFile& read, const OverrideStats& os,
    bool have_overrides, const std::string& ltx_text)
{
    static const char* lighting[] = { "OrenNayar-Blin", "Blin-Phong", "Phong-Metal", "Metal-OrenNayar" };
    std::string h;
    h += "<!doctype html><html lang=\"ru\"><head><meta charset=\"utf-8\"><title>textures.b3 - металлы</title><style>"
         "body{font:14px/1.4 system-ui,sans-serif;margin:16px;background:#f4f4f2;color:#222}"
         "table{border-collapse:collapse;width:100%}td,th{padding:3px 8px;border-bottom:1px solid #ddd;text-align:left}"
         "th{position:sticky;top:0;background:#e8e8e4}img{width:64px;height:64px;object-fit:contain}"
         ".sw{display:inline-block;width:28px;height:18px;border:1px solid #888;vertical-align:middle}"
         "textarea{width:100%;height:220px;font:12px monospace}.num{font-variant-numeric:tabular-nums}"
         "#flt{width:320px;padding:4px}tr.on{background:#fff4d6}#msg{color:#2a6a2a}</style></head><body>";
    u32 candidates = 0, metals = 0;
    for (const B3Texture& t : b3.records)
    {
        candidates += (t.flags & B3T_METAL_CANDIDATE) != 0;
        metals += t.metalness > 0.5f;
    }
    h += "<h1>Металлы: разметка для b3_materials.ltx</h1><p>Записей " + std::to_string(b3.records.size()) +
        ", кандидатов " + std::to_string(candidates) + ", отмечено металлами сейчас " + std::to_string(metals) +
        ". Правки: " + (have_overrides ? "b3_materials.ltx (металл " + std::to_string(os.metal) + ", не металл " +
        std::to_string(os.dielectric) + ", полные " + std::to_string(os.material) + ")" : std::string("файла нет")) +
        ".</p><p>Отметьте металлы флажками и нажмите <b>Сохранить b3_materials.ltx</b> - выберите папку "
        "<code>gamedata\\configs</code> (браузер без выбора папки кладёт файл в «Загрузки» - перенесите его туда). "
        "Разделы <code>[dielectric]</code> и <code>[material]</code> прежнего файла сохраняются, <code>[metal]</code> - "
        "по флажкам. Затем снова <code>xrAssetsBuild -textures</code> и <code>-levels</code>.</p>"
        "<p><button onclick=\"save()\">Сохранить b3_materials.ltx</button> <button onclick=\"navigator.clipboard.writeText("
        "document.getElementById('out').value)\">Скопировать</button> <span id=\"msg\"></span></p>"
        "<textarea id=\"out\" readonly></textarea><p><input id=\"flt\" placeholder=\"фильтр по имени\""
        " oninput=\"flt()\"></p><table><tr><th></th><th>миниатюра</th><th>текстура</th><th>цвет</th>"
        "<th>глянец</th><th>шерох.</th><th>модель .thm</th><th>почему кандидат</th></tr>";
    for (const B3Texture& t : b3.records)
    {
        if (!(t.flags & B3T_METAL_CANDIDATE) && t.metalness <= 0.5f)
            continue;
        const std::string name = texture_name(b3, t);
        const bool on = t.metalness > 0.5f;
        std::string why;
        if (name.compare(0, 4, "mtl\\") == 0)
            why = "папка mtl";
        if (t.lighting == 2 || t.lighting == 3)
            why += std::string(why.empty() ? "" : ", ") + "модель " + lighting[t.lighting];
        if (why.empty())
            why = "b3_materials.ltx";
        char nums[64];
        std::snprintf(nums, sizeof(nums), "<td class=\"num\">%.3f</td><td class=\"num\">%.2f</td>", t.gloss, t.roughness);
        char model[64];
        std::snprintf(model, sizeof(model), "%s %.2f", t.lighting < 4 ? lighting[t.lighting] : "?", t.lighting_weight);
        h += std::string("<tr") + (on ? " class=\"on\"" : "") + " data-n=\"" + html_escape(name) +
            "\"><td><input type=\"checkbox\" onchange=\"upd()\"" + (on ? " checked" : "") + "></td><td><img src=\"" +
            thumbnail(read, name) + "\" alt=\"\"></td><td>" + html_escape(name) + "</td><td><span class=\"sw\" "
            "style=\"background:" + srgb_hex(t.albedo) + "\"></span></td>" + nums + "<td>" + model + "</td><td>" + why +
            "</td></tr>";
    }
    // net388: textarea - весь будущий файл: прежний без [metal] + [metal] по флажкам.
    h += "</table><script>var LTX=" + js_string(ltx_text) + ";" + R"JS(
function build(){
  var metal=['[metal]'];
  document.querySelectorAll('tr[data-n]').forEach(function(t){
    var c=t.querySelector('input').checked; t.className=c?'on':''; if(c) metal.push(t.dataset.n);});
  var out=[], skip=false, done=false;
  LTX.replace(/^﻿/,'').split(/\r?\n/).forEach(function(l){
    var s=l.replace(/;.*/,'').trim().toLowerCase();
    if(s.charAt(0)=='['){ skip=s.indexOf('[metal]')==0; if(skip&&!done){ out=out.concat(metal); done=true; } }
    if(!skip) out.push(l);});
  if(!done) out=out.concat([''],metal);
  return out.join('\r\n').replace(/\s+$/,'')+'\r\n';
}
function upd(){ document.getElementById('out').value=build(); }
function msg(s){ document.getElementById('msg').textContent=s; }
async function save(){
  var text='﻿'+build();
  if(window.showSaveFilePicker){
    try{
      var h=await showSaveFilePicker({suggestedName:'b3_materials.ltx',
        types:[{description:'b3_materials.ltx',accept:{'text/plain':['.ltx']}}]});
      var w=await h.createWritable(); await w.write(text); await w.close();
      msg('Сохранено: '+h.name+' - теперь xrAssetsBuild -textures и -levels'); return;
    }catch(e){ if(e.name=='AbortError') return; }
  }
  var a=document.createElement('a');
  a.href=URL.createObjectURL(new Blob([text],{type:'text/plain'})); a.download='b3_materials.ltx'; a.click();
  msg('Файл в «Загрузках» - перенесите в gamedata\\configs');
}
function flt(){ var f=document.getElementById('flt').value.toLowerCase();
  document.querySelectorAll('tr[data-n]').forEach(function(t){ t.style.display=t.dataset.n.indexOf(f)<0?'none':''; }); }
upd();
</script></body></html>)JS";
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(h.data(), std::streamsize(h.size())))
    {
        std::printf("! can't write %s\n", out.string().c_str());
        return false;
    }
    std::printf("  report %s (%u candidates, %.1f MB)\n", out.string().c_str(), candidates, double(h.size()) / 1048576.0);
    return true;
}

// net385 (B3.4.1): textures.b3 по всем .dds в <gamedata>/textures.
// net393 (B3.6): имена .dds в <gamedata>/textures (общий для -textures и -check).
std::vector<std::string> texture_names(const fs::path& root, std::string& error)
{
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file())
            continue;
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (ext != ".dds")
            continue;
        names.push_back(normalize_texture_name(fs::relative(it->path(), root, ec).generic_string()));
    }
    if (ec || names.empty())
        error = ec ? ec.message() : "empty";
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

// net393 (B3.6): -check <gamedata> - сверка textures.b3, level.b3 и meshes.b3 с исходниками без записи.
// Устаревшее - строкой с «!», в конце - команда пересборки; код возврата 1, если что-то устарело.
bool check_all(const fs::path& gamedata, const TexturesOptions& texture_options)
{
    u32 stale = 0;
    const auto warn = [&](const std::string& s) {
        std::printf("  ! %s\n", s.c_str());
        ++stale;
    };
    // текстуры: собрать в памяти и сравнить имена и хеши; правки - хеш b3_materials.ltx
    const fs::path troot = gamedata / "textures";
    std::map<std::string, u32> fresh_hash;
    {
        std::string error;
        const std::vector<std::string> names = texture_names(troot, error);
        TexturesStats st;
        const TexturesB3 fresh = build_textures_b3(names, file_reader(troot), texture_options, st);
        for (const B3Texture& t : fresh.records)
            fresh_hash[texture_name(fresh, t)] = t.hash;
        std::vector<u8> bytes;
        TexturesB3 have;
        if (!read_file(troot / "textures.b3", bytes))
            warn("textures.b3: missing");
        else if (!read_textures_b3({ bytes.data(), bytes.size() }, have, error))
            warn("textures.b3: " + error);
        else
        {
            u32 changed = 0, gone = 0, added = 0;
            std::map<std::string, u32> old;
            for (const B3Texture& t : have.records)
                old[texture_name(have, t)] = t.hash;
            for (const auto& [n, h] : old)
            {
                const auto it = fresh_hash.find(n);
                gone += it == fresh_hash.end();
                changed += it != fresh_hash.end() && it->second != h;
            }
            for (const auto& [n, h] : fresh_hash)
                added += !old.count(n);
            u32 ltx_hash = 0;
            std::vector<u8> ltx;
            if (read_file(gamedata / "configs" / "b3_materials.ltx", ltx))
            {
                MaterialOverrides o;
                std::string e;
                if (parse_material_overrides({ ltx.data(), ltx.size() }, o, e))
                    ltx_hash = o.hash;
            }
            std::printf("* textures.b3: %zu records; changed %u, new %u, gone %u%s\n", have.records.size(), changed, added,
                gone, ltx_hash != have.header.overrides_hash ? ", b3_materials.ltx changed" : "");
            if (changed || added || gone)
                warn("textures.b3 is out of date (" + std::to_string(changed + added + gone) + " textures)");
            if (ltx_hash != have.header.overrides_hash)
                warn("b3_materials.ltx changed after textures.b3 was built");
        }
    }
    // уровни: level.b3 против уровня (окна, хеши, деревья, материалы по порядку) и хеши текстур материалов
    {
        u32 ok = 0, levels = 0;
        std::error_code ec;
        std::vector<fs::path> dirs;
        for (const fs::directory_entry& e : fs::directory_iterator(gamedata / "levels", ec))
            if (e.is_directory() && fs::exists(e.path() / "level"))
                dirs.push_back(e.path());
        std::sort(dirs.begin(), dirs.end());
        for (const fs::path& dir : dirs)
        {
            ++levels;
            const std::string name = dir.filename().string();
            std::vector<u8> lb, gb, xb, bb;
            std::string error;
            Level level;
            Geometry geom, geomx;
            const bool has_fast = read_file(dir / "level.geomx", xb);
            if (!read_file(dir / "level", lb) || !read_file(dir / "level.geom", gb) ||
                !parse_level({ lb.data(), lb.size() }, level, error) || !parse_geometry({ gb.data(), gb.size() }, geom, error) ||
                (has_fast && !parse_geometry({ xb.data(), xb.size() }, geomx, error)))
            {
                warn(name + ": can't read the level " + error);
                continue;
            }
            LevelB3 b3;
            if (!read_file(dir / "level.b3", bb))
            {
                warn(name + ": level.b3 missing");
                continue;
            }
            if (!read_level_b3({ bb.data(), bb.size() }, b3, error))
            {
                warn(name + ": " + error);
                continue;
            }
            if (const std::string bad = verify_level_b3(b3, level, geom, has_fast ? &geomx : nullptr); !bad.empty())
            {
                warn(name + ": level.b3 differs from the level (" + bad + ")");
                continue;
            }
            u32 materials = 0;
            for (const B3ShaderMaterial& m : b3.materials)
                if (m.texture_hash && !(m.flags & B3M_LEVEL_TEXTURE))
                {
                    const auto it = fresh_hash.find(material_texture(b3, m));
                    materials += it != fresh_hash.end() && it->second != m.texture_hash;
                }
            if (b3.materials.empty())
                warn(name + ": level.b3 without materials (built before net386)");
            else if (materials)
                warn(name + ": " + std::to_string(materials) + " materials from changed textures");
            else if (b3.trees.empty() && std::any_of(level.visuals.begin(), level.visuals.end(),
                         [](const Visual& v) { return v.type == VT_TREE_ST || v.type == VT_TREE_PM; }))
                warn(name + ": level.b3 without tree proxies (built before net389)");
            else
                ++ok;
        }
        std::printf("* levels: %u, up to date %u\n", levels, ok);
    }
    // модели: meshes.b3 против OGF; новые модели
    {
        const fs::path mroot = gamedata / "meshes";
        std::vector<u8> bytes;
        MeshesB3 b3;
        std::string error;
        if (!fs::exists(mroot))
            std::printf("* meshes: no gamedata\\meshes\n");
        else if (!read_file(mroot / "meshes.b3", bytes))
            warn("meshes.b3: missing");
        else if (!read_meshes_b3({ bytes.data(), bytes.size() }, b3, error))
            warn("meshes.b3: " + error);
        else
        {
            std::set<std::string> have;
            for (const B3MeshPart& r : b3.parts)
                have.insert(mesh_name(b3, r.model));
            u32 models = 0, added = 0;
            std::error_code ec;
            for (fs::recursive_directory_iterator it(mroot, ec), end; !ec && it != end; it.increment(ec))
            {
                std::string ext = it->path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                if (it->is_regular_file() && ext == ".ogf")
                {
                    ++models;
                    added += !have.count(normalize_model_name(fs::relative(it->path(), mroot).generic_string()));
                }
            }
            const std::string bad = verify_meshes_b3(b3, file_reader(mroot));
            std::printf("* meshes.b3: %zu parts of %zu models; on disk %u models, new %u\n", b3.parts.size(), have.size(),
                models, added);
            if (!bad.empty())
                warn("meshes.b3 differs from the models (" + bad + ")");
            if (added)
                warn("meshes.b3: " + std::to_string(added) + " models without records");
        }
    }
    if (stale)
        std::printf("! render data is out of date (%u) - rebuild: xrAssetsBuild -all \"%s\"\n", stale, gamedata.string().c_str());
    else
        std::printf("* render data is up to date\n");
    return stale == 0;
}

bool build_textures(const fs::path& gamedata, const TexturesOptions& options, bool dry, bool report)
{
    const fs::path root = gamedata / "textures";
    std::string list_error;
    const std::vector<std::string> names = texture_names(root, list_error); // net393: общий с -check
    if (names.empty())
    {
        std::printf("! %s: no textures (%s)\n", root.string().c_str(), list_error.c_str());
        return false;
    }

    const ReadFile read = [&](const std::string& relative, std::vector<u8>& bytes) {
        std::string generic = relative;
        std::replace(generic.begin(), generic.end(), '\\', '/');
        return read_file(root / generic, bytes);
    };
    TexturesStats st;
    TexturesB3 b3 = build_textures_b3(names, read, options, st);
    std::printf("* textures: %u .dds -> %u records; skipped %u bump/normal, %u cube, failed %u; %.2f s\n", st.files,
        st.records, st.skipped_bump, st.skipped_cube, st.failed, st.seconds);
    std::printf("    alpha %u, bump %u (missing %u), no .thm %u, detail %u, metal candidates %u\n", st.with_alpha,
        st.with_bump, st.bump_missing, st.no_thm, st.with_detail, st.metal_candidates);
    static const char* formats[] = { "?", "BC1", "BC2", "BC3", "BC4", "BC5", "RGBA8", "RGB8", "L8", "A8", "L8A8" };
    std::string by;
    for (const auto& [f, n] : st.by_format)
        by += std::string(" ") + (f < std::size(formats) ? formats[f] : "?") + " " + std::to_string(n);
    std::printf("    formats:%s\n", by.c_str());
    for (const std::string& e : st.errors)
        std::printf("  ! %s\n", e.c_str());

    // net387 (B3.4.3): правки человека - configs/b3_materials.ltx
    OverrideStats os;
    bool have_overrides = false;
    std::string ltx_text; // для отчёта (net388)
    {
        const fs::path ltx = gamedata / "configs" / "b3_materials.ltx";
        std::vector<u8> bytes;
        if (read_file(ltx, bytes))
        {
            ltx_text.assign(bytes.begin(), bytes.end());
            MaterialOverrides o;
            std::string error;
            if (!parse_material_overrides({ bytes.data(), bytes.size() }, o, error))
            {
                std::printf("! %s\n", error.c_str());
                return false;
            }
            apply_material_overrides(b3, o, os);
            have_overrides = true;
            std::printf("    b3_materials.ltx: metal %u, dielectric %u, material %u textures\n", os.metal, os.dielectric,
                os.material);
            for (const std::string& u : os.unused)
                std::printf("  ! b3_materials.ltx(%s - no such texture\n", u.c_str());
        }
        else
        {
            // net388: файла нет - заготовка с описанием формата (правил нет, металличность 0 везде).
            ltx_text = material_overrides_template();
            std::ofstream f;
            if (!dry)
            {
                std::error_code ec;
                fs::create_directories(ltx.parent_path(), ec);
                f.open(ltx, std::ios::binary | std::ios::trunc);
            }
            if (dry)
                std::printf("    (no configs\\b3_materials.ltx - metalness 0 everywhere; -dry: template not written)\n");
            else if (f && f.write(ltx_text.data(), std::streamsize(ltx_text.size())))
                std::printf("    created %s (template, no rules) - metalness 0 everywhere\n", ltx.string().c_str());
            else
                std::printf("  ! can't write %s - metalness 0 everywhere\n", ltx.string().c_str());
        }
    }
    // Проверка глазами: несколько известных текстур в sRGB (как в разведке B3.0).
    const auto to_srgb = [](float c) {
        return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f;
    };
    for (const char* probe : { "grnd\\grnd_concrete_01", "mtl\\mtl_barrel_big_rust", "trees\\trees_bark_a_01" })
        if (const B3Texture* t = find_texture(b3, probe))
            std::printf("    %-28s srgb (%.2f %.2f %.2f) opacity %.2f gloss %.3f rough %.2f%s\n", probe,
                to_srgb(t->albedo[0]), to_srgb(t->albedo[1]), to_srgb(t->albedo[2]), t->opacity, t->gloss,
                t->roughness, t->metalness > 0.5f ? " metal" : (t->flags & B3T_METAL_CANDIDATE) ? " metal?" : "");

    const std::vector<u8> bytes = write_textures_b3(b3);
    TexturesB3 back;
    std::string error;
    if (!read_textures_b3({ bytes.data(), bytes.size() }, back, error))
    {
        std::printf("! textures.b3: %s\n", error.c_str());
        return false;
    }
    if (report)
        write_report(root / "textures_b3_report.html", b3, read, os, have_overrides, ltx_text);
    // net393: нечитаемые текстуры перечислены выше ("! имя: причина") - не повод останавливать -all
    if (dry)
        return true;
    const fs::path out = root / "textures.b3";
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())))
    {
        std::printf("! can't write %s\n", out.string().c_str());
        return false;
    }
    std::printf("  written %s (%.1f KB)\n", out.string().c_str(), double(bytes.size()) / 1024.0);
    return true;
}

void usage()
{
    std::printf("usage: xrAssetsBuild -gamedata <path> [-only a,b] [keys]  (levels are searched automatically, net1090)\n"
                "       xrAssetsBuild [-error m] [-lock_border] [-threads n] [-dry] <level dir>... | -levels <dir>\n"
                "       xrAssetsBuild [-threads n] [-mip side] [-dry] [-report] -textures <gamedata>\n"
                "       -report with levels: level_b3_trees.html (tree shadow masks, net390)\n"
                "       xrAssetsBuild [-threads n] [-dry] [-report] -meshes <gamedata> (meshes.b3, net392)\n"
                "       xrAssetsBuild -vg0 <edge cm> <level dir>... (bake census of tessellated statics, net1078)\n"
                "       xrAssetsBuild [-threads n] [-dry] [-report] -all <gamedata> (all of the above, net393)\n"
                "       xrAssetsBuild -check <gamedata> (compare all .b3 with sources, no writes, net393)\n");
}
} // namespace

// net392 (B3.5.1): meshes.b3 - прокси частей моделей gamedata/meshes; группа для сводки - папка (у dynamics -
// подпапка: оружие, машины...).
std::string mesh_group(const std::string& model)
{
    const size_t a = model.find('\\');
    std::string g = model.substr(0, a);
    if (g == "dynamics" && a != std::string::npos)
    {
        const size_t b = model.find('\\', a + 1);
        if (b != std::string::npos)
            g += "\\" + model.substr(a + 1, b - a - 1);
    }
    return g;
}

// Картинки разницы масок для отчёта: исходник против прокси по трём направлениям (кадр 256).
void mask_images(const MaskMesh& source, const MaskMesh& proxied, MaskDiff diff[3], std::string image[3])
{
    const auto directions = sun_directions();
    for (size_t k = 0; k < directions.size() && k < 3; ++k)
    {
        const MaskFrame f = mask_frame(source, directions[k].data(), 256);
        std::vector<u8> ms, mp;
        rasterize_mask(f, source, ms);
        rasterize_mask(f, proxied, mp);
        diff[k] = compare_masks(f, ms, mp, 8);
        std::vector<u8> px(ms.size());
        for (size_t i = 0; i < px.size(); ++i)
            px[i] = u8(ms[i] && mp[i] ? 1 : ms[i] ? 2 : mp[i] ? 3 : 0);
        image[k] = "data:image/png;base64," +
            base64(encode_png_indexed(f.width, f.height, px.data(), { 0xF4F4F0, 0x5A5A5A, 0xD0402A, 0x2A6AD0 }));
    }
}

void write_meshes_report(const fs::path& out, const fs::path& gamedata, const MeshesB3& b3,
    const std::map<std::string, std::array<u64, 4>>& groups)
{
    // худшие 60 частей по расхождению маски (без прокси - отдельным списком)
    std::vector<const B3MeshPart*> worst, none;
    for (const B3MeshPart& r : b3.parts)
        (r.index_count ? worst : none).push_back(&r);
    std::sort(worst.begin(), worst.end(), [](const B3MeshPart* a, const B3MeshPart* b) { return a->shadow_diff > b->shadow_diff; });
    if (worst.size() > 60)
        worst.resize(60);
    std::string h = "<!doctype html><html lang=\"ru\"><head><meta charset=\"utf-8\"><title>meshes.b3: тени моделей</title>"
        "<style>body{font:14px/1.4 system-ui,sans-serif;margin:16px;background:#f4f4f2;color:#222}table{border-collapse:"
        "collapse}td,th{padding:3px 8px;border-bottom:1px solid #ddd;text-align:left;vertical-align:top}th{background:"
        "#e8e8e4}.num{font-variant-numeric:tabular-nums;text-align:right}img{width:150px;height:150px;object-fit:"
        "contain;background:#fff;image-rendering:pixelated}</style></head><body><h1>meshes.b3: маски тени моделей</h1>"
        "<p>Прокси - подмножество вершин части, ошибка подобрана по маске тени (5, 2, 1, 0,5, 0,25 см; мягкое "
        "расхождение по блокам 1/32 кадра не больше " + std::to_string(int(b3.header.shadow_tolerance * 100 + 0.5f)) +
        " %). Серое - тень у обоих, красное - пропала у прокси, синее - лишняя.</p><h2>По группам</h2><table><tr>"
        "<th>группа</th><th class=\"num\">частей</th><th class=\"num\">треуг.</th><th class=\"num\">прокси</th>"
        "<th class=\"num\">%</th></tr>";
    for (const auto& [g, a] : groups)
    {
        char row[256];
        std::snprintf(row, sizeof(row), "<tr><td>%s</td><td class=\"num\">%llu</td><td class=\"num\">%llu</td>"
            "<td class=\"num\">%llu</td><td class=\"num\">%.1f</td></tr>", html_escape(g).c_str(),
            (unsigned long long)a[0], (unsigned long long)a[1], (unsigned long long)a[2], a[1] ? 100.0 * a[2] / a[1] : 0.0);
        h += row;
    }
    h += "</table><h2>Худшие части с прокси</h2><table><tr><th>модель / часть</th><th class=\"num\">треуг.</th>"
         "<th class=\"num\">прокси</th><th class=\"num\">ошибка, см</th><th class=\"num\">мягкое, %</th><th>35°</th>"
         "<th>60°</th><th>85°</th></tr>";
    std::map<std::string, std::unique_ptr<AlphaMap>> alpha_cache;
    const ReadFile read_meshes = file_reader(gamedata / "meshes"), read_textures = file_reader(gamedata / "textures");
    for (const B3MeshPart* r : worst)
    {
        const std::string model = mesh_name(b3, r->model);
        std::vector<u8> bytes;
        std::vector<OgfPart> parts;
        u32 skipped = 0;
        std::string error;
        if (!read_meshes(model + ".ogf", bytes) || !parse_ogf({ bytes.data(), bytes.size() }, parts, skipped, error) ||
            r->part >= parts.size())
            continue;
        const OgfPart& p = parts[r->part];
        MaskMesh source = mask_mesh(p.vb, p.indices, p.window, nullptr, 0, 1.f);
        MaskMesh proxied = mask_mesh(p.vb, p.indices, p.window, b3.indices.data() + r->index_offset, r->index_count, 1.f);
        if (r->flags & B3MP_ALPHA_TEST)
            source.alpha = proxied.alpha = tree_alpha(read_textures, mesh_name(b3, r->texture), alpha_cache);
        MaskDiff diff[3];
        std::string image[3];
        mask_images(source, proxied, diff, image);
        char nums[256];
        std::snprintf(nums, sizeof(nums), "<td class=\"num\">%u</td><td class=\"num\">%u</td><td class=\"num\">%.2f</td>"
            "<td class=\"num\">%.1f / %.1f / %.1f</td>", r->icount / 3, r->index_count / 3, 100.f * r->error,
            100.f * diff[0].soft, 100.f * diff[1].soft, 100.f * diff[2].soft);
        h += "<tr><td>" + html_escape(model) + " / " + std::to_string(r->part) + "<br><small>" +
            html_escape(mesh_name(b3, r->texture)) + ", " + html_escape(mesh_name(b3, r->shader)) + "</small></td>" + nums;
        for (const std::string& img : image)
            h += "<td><img src=\"" + img + "\" alt=\"\"></td>";
        h += "</tr>";
    }
    h += "</table><h2>Без прокси (" + std::to_string(none.size()) + ")</h2><p>";
    for (const B3MeshPart* r : none)
        h += html_escape(mesh_name(b3, r->model)) + " / " + std::to_string(r->part) + " (" + std::to_string(r->icount / 3) +
            ")<br>";
    h += "</p></body></html>";
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(h.data(), std::streamsize(h.size())))
        std::printf("! can't write %s\n", out.string().c_str());
    else
        std::printf("  report %s (%.1f MB)\n", out.string().c_str(), double(h.size()) / 1048576.0);
}

bool build_meshes(const fs::path& gamedata, const MeshesOptions& options, bool dry, bool report)
{
    const fs::path root = gamedata / "meshes";
    std::vector<std::string> models;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
    {
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (it->is_regular_file() && ext == ".ogf")
            models.push_back(normalize_model_name(fs::relative(it->path(), root).generic_string()));
    }
    if (ec || models.empty())
    {
        std::printf("! no .ogf in %s\n", root.string().c_str());
        return false;
    }
    MeshesStats st;
    const MeshesB3 b3 = build_meshes_b3(models, file_reader(root), file_reader(gamedata / "textures"), options, st);
    std::printf("* meshes: %u models, %u parts -> %llu -> %llu tris (%.1f%%; coarsest SWI %.1f%%); refined %u, no proxy %u "
                "(rejected %u), skipped %u, failed %u; %.2f s\n",
        st.models, st.parts, (unsigned long long)st.tris, (unsigned long long)st.proxy_tris, percent(st.proxy_tris, st.tris),
        percent(st.lowest_tris, st.tris), st.refined, st.parts - st.proxied, st.rejected, st.skipped, st.failed, st.seconds);
    for (const std::string& e : st.errors)
        std::printf("  ! %s\n", e.c_str());
    std::map<std::string, std::array<u64, 4>> groups; // частей, треугольников, прокси, без прокси
    for (const B3MeshPart& r : b3.parts)
    {
        auto& g = groups[mesh_group(mesh_name(b3, r.model))];
        ++g[0];
        g[1] += r.icount / 3;
        g[2] += (r.index_count ? r.index_count : r.icount) / 3;
        g[3] += r.index_count == 0;
    }
    for (const auto& [g, a] : groups)
        std::printf("    %-26s %5llu parts %8llu -> %8llu tris (%.1f%%)%s\n", g.c_str(), (unsigned long long)a[0],
            (unsigned long long)a[1], (unsigned long long)a[2], percent(a[2], a[1]),
            a[3] ? (", no proxy " + std::to_string(a[3])).c_str() : "");
    const std::vector<u8> bytes = write_meshes_b3(b3);
    MeshesB3 back;
    std::string error;
    if (!read_meshes_b3({ bytes.data(), bytes.size() }, back, error))
    {
        std::printf("! %s\n", error.c_str());
        return false;
    }
    if (const std::string bad = verify_meshes_b3(back, file_reader(root)); !bad.empty())
    {
        std::printf("! verify: %s\n", bad.c_str());
        return false;
    }
    if (report)
        write_meshes_report(root / "meshes_b3_report.html", gamedata, back, groups);
    // net393: нечитаемые модели перечислены выше - не повод останавливать -all
    if (dry)
        return true;
    const fs::path out = root / "meshes.b3";
    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f || !f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())))
    {
        std::printf("! can't write %s\n", out.string().c_str());
        return false;
    }
    std::printf("  written %s (%.1f MB)\n", out.string().c_str(), double(bytes.size()) / 1048576.0);
    return true;
}

// net1090: -gamedata <папка> - уровни ищутся сами: <папка>/levels, иначе (папка выше gamedata, сама levels или папка
// уровня) - обход вглубь до 5 уровней; уровень = папка с файлом "level". Папки внутри найденного уровня не смотрим
static void find_levels(const fs::path& root, int depth, std::vector<fs::path>& out)
{
    std::error_code ec;
    if (fs::is_regular_file(root / "level", ec))
    {
        out.push_back(root);
        return;
    }
    if (depth <= 0)
        return;
    for (const fs::directory_entry& e : fs::directory_iterator(root, ec))
        if (e.is_directory(ec))
            find_levels(e.path(), depth - 1, out);
}
// имя игровой папки gamedata для сообщений: найденный <...>/levels/<имя>
static std::vector<fs::path> locate_levels(const fs::path& root)
{
    std::vector<fs::path> out;
    std::error_code ec;
    if (fs::is_directory(root / "gamedata" / "levels", ec))
        find_levels(root / "gamedata" / "levels", 1, out);
    else if (fs::is_directory(root / "levels", ec))
        find_levels(root / "levels", 1, out);
    if (out.empty())
        find_levels(root, 5, out);
    return out;
}

int main(int argc, char** argv)
{
    BuildOptions options;
    TexturesOptions texture_options;
    bool dry = false, report = false;
    float vg0_edge_cm = 0.f, vg_min_cm = 1.f, vg_bake_cm = 0.f, vg_edge_cm = 0.f;
    std::string vg_out;
    bool vg_no_dag = false;
    fs::path vg_check;
    fs::path vg_obj;
    std::vector<fs::path> dirs;
    fs::path textures_gamedata, meshes_gamedata, check_gamedata;
    std::string only; // net1090
    MeshesOptions mesh_options;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "-error" && i + 1 < argc)
            options.proxy.error = float(std::atof(argv[++i]));
        else if (a == "-lock_border")
            options.proxy.lock_border = true;
        else if (a == "-no_clusters") // net881 (GD1)
            options.clusters = false;
        else if (a == "-vg0" && i + 1 < argc) // net1078: перепись запекания, длина ребра в см
            vg0_edge_cm = float(std::atof(argv[++i]));
        else if (a == "-threads" && i + 1 < argc) // net1366: потоков запекания vg
            g_threads = unsigned(std::max(0, std::atoi(argv[++i])));
        else if (a == "-vg_bake" && i + 1 < argc) // net1081: сухой прогон запекания
            vg_bake_cm = float(std::atof(argv[++i]));
        else if (a == "-vg_edge" && i + 1 < argc) // net1082: запечь и записать level.vg
            vg_edge_cm = float(std::atof(argv[++i]));
        else if (a == "-vg_check" && i + 1 < argc) // net1083: сверить level.vg
            vg_check = argv[++i];
        else if (a == "-vg_no_dag") // net1083: без DAG (только плотные кластеры)
            vg_no_dag = true;
        else if (a == "-vg_out" && i + 1 < argc) // имя варианта: level.vg_<имя>
            vg_out = argv[++i];
        else if (a == "-vg_obj" && i + 1 < argc)
            vg_obj = argv[++i];
        else if (a == "-vg_min" && i + 1 < argc) // net1079: рельеф участка меньше (см) - не делится
            vg_min_cm = float(std::atof(argv[++i]));
        else if (a == "-no_lods") // net948 (FP5.1)
            options.lods = false;
        else if (a == "-threads" && i + 1 < argc)
            mesh_options.threads = texture_options.threads = options.threads = unsigned(std::atoi(argv[++i]));
        else if (a == "-mip" && i + 1 < argc)
            texture_options.max_side = unsigned(std::max(4, std::atoi(argv[++i])));
        else if (a == "-textures" && i + 1 < argc)
            textures_gamedata = argv[++i];
        else if (a == "-meshes" && i + 1 < argc) // net392
            meshes_gamedata = argv[++i];
        else if (a == "-all" && i + 1 < argc) // net393: textures.b3, уровни, meshes.b3 - по порядку
        {
            textures_gamedata = meshes_gamedata = argv[++i];
            std::error_code ec;
            for (const fs::directory_entry& e : fs::directory_iterator(textures_gamedata / "levels", ec))
                if (e.is_directory() && fs::exists(e.path() / "level"))
                    dirs.push_back(e.path());
        }
        else if (a == "-gamedata" && i + 1 < argc) // net1090: уровни ищутся сами
        {
            const fs::path root = argv[++i];
            const std::vector<fs::path> found = locate_levels(root);
            if (found.empty())
            {
                std::printf("! no levels found under %s (looking for folders with a 'level' file)\n", root.string().c_str());
                return 1;
            }
            for (const fs::path& p : found)
                dirs.push_back(p);
            std::printf("* %zu level(s) found under %s\n", found.size(), root.string().c_str());
        }
        else if (a == "-only" && i + 1 < argc) // net1090: имена уровней через запятую (после -gamedata/-levels/-all)
            only += "," + std::string(argv[++i]) + ",";
        else if (a == "-check" && i + 1 < argc) // net393
            check_gamedata = argv[++i];
        else if (a == "-dry")
            dry = true;
        else if (a == "-report")
            report = true;
        else if (a == "-levels" && i + 1 < argc)
        {
            std::error_code ec;
            for (const fs::directory_entry& e : fs::directory_iterator(argv[++i], ec))
                if (e.is_directory() && fs::exists(e.path() / "level"))
                    dirs.push_back(e.path());
            if (ec)
            {
                std::printf("! can't list %s\n", argv[i]);
                return 1;
            }
        }
        else if (!a.empty() && a[0] == '-')
        {
            usage();
            return 1;
        }
        else // net1092: папка без файла "level" (gamedata, игра, levels) - уровни ищутся сами, как у -gamedata
        {
            std::error_code ec;
            const fs::path p(a);
            if (fs::is_regular_file(p / "level", ec))
                dirs.push_back(p);
            else
            {
                const std::vector<fs::path> found = locate_levels(p);
                if (found.empty())
                    dirs.push_back(p); // прежнее сообщение об ошибке
                else
                {
                    std::printf("* %zu level(s) found under %s\n", found.size(), a.c_str());
                    dirs.insert(dirs.end(), found.begin(), found.end());
                }
            }
        }
    }
    for (fs::path& d : dirs) // net1093: путь уровня - абсолютный и без хвостового разделителя (gamedata считается по родителям)
    {
        std::error_code ec;
        const fs::path abs = fs::absolute(d, ec).lexically_normal();
        if (!ec)
            d = abs.has_filename() ? abs : abs.parent_path();
    }
    if (!only.empty()) // net1090: оставить только названные уровни
    {
        std::vector<fs::path> keep;
        for (const fs::path& p : dirs)
            if (only.find("," + p.filename().string() + ",") != std::string::npos)
                keep.push_back(p);
        dirs = keep;
        if (dirs.empty())
        {
            std::printf("! -only: none of the named levels found\n");
            return 1;
        }
    }
    if (!vg_check.empty()) // net1083: сверка записанного level.vg отдельным процессом (память)
    {
        std::vector<u8> bytes;
        std::string err;
        if (!read_file(vg_check, bytes))
        {
            std::printf("! %s: cannot read\n", vg_check.string().c_str());
            return 1;
        }
        const Span file{ bytes.data(), bytes.size() };
        if (level_vg_version(file) == vg_version_paged) // net1095 (VG5)
        {
            LevelVgPaged vg;
            if (!read_level_vg_paged(file, vg, err) || !verify_level_vg_paged(vg, err))
            {
                std::printf("! %s: %s\n", vg_check.string().c_str(), err.c_str());
                return 1;
            }
            std::printf("* %s: ok (paged v2) - edge %.1f cm, relief %.1f cm, formula %u, %u visuals, %llu tris, %zu clusters, %zu pages "
                        "(%u root, %.1f MB roots), %zu groups, page data %.1f MB, max page %.1f KB\n",
                vg_check.string().c_str(), vg.header.edge_cm, vg.header.relief_min_cm, vg.header.formula_version,
                vg.header.visuals, (unsigned long long)vg.header.triangles, vg.clusters.size(), vg.pages.size(),
                vg.info.root_pages, double(vg.info.root_bytes) / (1024.0 * 1024.0), vg.groups.size(),
                double(vg.info.page_data_bytes) / (1024.0 * 1024.0), double(vg.info.max_page_bytes) / 1024.0);
            return 0;
        }
        LevelVg vg;
        if (!read_level_vg(file, vg, err))
        {
            std::printf("! %s: %s\n", vg_check.string().c_str(), err.c_str());
            return 1;
        }
        bytes = {};
        if (!verify_level_vg(vg, err))
        {
            std::printf("! %s: %s\n", vg_check.string().c_str(), err.c_str());
            return 1;
        }
        u32 max_span = 0, rec_over = 0;
        u64 over = 0;
        vg_span_stats(vg, max_span, over, rec_over);
        std::printf("    cluster vertex span: max %u, %llu clusters >= 65536 (%u records)\n", max_span, (unsigned long long)over, rec_over);
        std::printf("* %s: ok (v1, rebuild for streaming) - edge %.1f cm, relief %.1f cm, formula %u, %u visuals, %llu tris, %zu clusters%s\n",
            vg_check.string().c_str(), vg.header.edge_cm, vg.header.relief_min_cm, vg.header.formula_version,
            vg.header.visuals, (unsigned long long)vg.header.triangles, vg.clusters.size(), vg.dag.empty() ? "" : ", DAG");
        return 0;
    }
    if (vg_bake_cm > 0.f || vg_edge_cm > 0.f) // net1081 / net1082
    {
        std::sort(dirs.begin(), dirs.end());
        int bad = 0;
        for (const fs::path& d : dirs)
        {
            stage_log::reset();
            bad += vg_bake_one(d, (vg_edge_cm > 0.f ? vg_edge_cm : vg_bake_cm) / 100.f, vg_min_cm / 100.f, vg_obj, vg_edge_cm > 0.f, vg_out, vg_no_dag) ? 0 : 1;
            stage_log::lap("level.vg bake and write [" + d.filename().string() + "]");
        }
        return bad ? 1 : 0;
    }
    if (vg0_edge_cm > 0.f) // net1078
    {
        std::sort(dirs.begin(), dirs.end());
        int bad = 0;
        for (const fs::path& d : dirs)
            bad += vg0_one(d, vg0_edge_cm / 100.f, vg_min_cm / 100.f) ? 0 : 1;
        return bad ? 1 : 0;
    }
    if (!check_gamedata.empty()) // net393: только сверка, ничего не пишет
        return check_all(check_gamedata, texture_options) ? 0 : 1;
    if (!textures_gamedata.empty())
    {
        std::printf("xrAssetsBuild: textures.b3, mip <= %u\n", texture_options.max_side);
        stage_log::reset();
        const bool textures_ok = build_textures(textures_gamedata, texture_options, dry, report);
        stage_log::lap("textures.b3 (build_textures)");
        if (!textures_ok)
            return 1;
        if (dirs.empty() && meshes_gamedata.empty())
            return 0;
    }
    if (!meshes_gamedata.empty()) // net392
    {
        std::printf("xrAssetsBuild: meshes.b3, shadow tolerance %.0f%%\n", 100.f * mesh_options.shadow_tolerance);
        stage_log::reset();
        const bool meshes_ok = build_meshes(meshes_gamedata, mesh_options, dry, report);
        stage_log::lap("meshes.b3 (build_meshes)");
        if (!meshes_ok)
            return 1;
        if (dirs.empty())
            return 0;
    }
    if (dirs.empty() || options.proxy.error <= 0.f)
    {
        usage();
        return 1;
    }
    std::sort(dirs.begin(), dirs.end());
    std::printf("xrAssetsBuild: proxy error %.3f m%s, %zu level(s)\n", options.proxy.error,
        options.proxy.lock_border ? ", locked borders" : "", dirs.size());
    int failed = 0;
    for (const fs::path& d : dirs)
        failed += build_one(d, options, texture_options.max_side, dry, report) ? 0 : 1;
    if (failed)
        std::printf("! %d level(s) failed\n", failed);
    return failed ? 1 : 0;
}
