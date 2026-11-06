// net385 (B3.4.1): см. TexturesB3.h.
#include "TexturesB3.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <set>
#include <thread>

namespace xray::assets
{
namespace
{
constexpr float def_gloss = 2.f / 255.f; // shaders/r3/common_defines.h

u32 fnv1a(u32 h, const void* data, size_t size)
{
    const u8* p = static_cast<const u8*>(data);
    for (size_t i = 0; i < size; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

u8 log2u(u32 v)
{
    u8 r = 0;
    while (v > 1)
        v >>= 1, ++r;
    return r;
}

bool ends_with(const std::string& s, const char* tail)
{
    const size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

void put(std::vector<u8>& out, const void* data, size_t size)
{
    const u8* p = static_cast<const u8*>(data);
    out.insert(out.end(), p, p + size);
}

void put_chunk(std::vector<u8>& out, u32 id, const std::vector<u8>& body)
{
    const u32 size = u32(body.size());
    put(out, &id, 4);
    put(out, &size, 4);
    put(out, body.data(), body.size());
}

template <typename F>
void run_parallel(size_t count, unsigned threads, const F& f)
{
    std::atomic<size_t> next{ 0 };
    const auto work = [&] {
        for (size_t k; (k = next.fetch_add(1)) < count;)
            f(k);
    };
    threads = threads ? threads : std::max(1u, std::thread::hardware_concurrency());
    threads = std::min<unsigned>(threads, 64);
    std::vector<std::thread> pool;
    for (unsigned i = 1; i < threads; ++i)
        pool.emplace_back(work);
    work();
    for (std::thread& t : pool)
        t.join();
}
} // namespace

std::string normalize_texture_name(std::string name)
{
    for (char& c : name)
    {
        if (c == '/')
            c = '\\';
        else if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    }
    if (ends_with(name, ".dds") || ends_with(name, ".thm"))
        name.resize(name.size() - 4);
    return name;
}

bool is_diffuse_texture(const std::string& name, const ThmInfo* thm)
{
    if (ends_with(name, "_bump") || ends_with(name, "_bump#") || ends_with(name, "_nm") || ends_with(name, "#"))
        return false;
    if (thm && (thm->type == 2 || thm->type == 3)) // bump, normal map
        return false;
    return true;
}

bool is_metal_candidate(const std::string& name, const ThmInfo* thm)
{
    if (name.compare(0, 4, "mtl\\") == 0)
        return true;
    return thm && (thm->material == 2 || thm->material == 3); // Phong-Metal, Metal-OrenNayar
}

float roughness_from_gloss(float gloss)
{
    static_assert(b3_roughness_mapping == 1, "update roughness_from_gloss");
    // Глянец ЗП - сила блика, а не гладкость, и он мал: по 854 текстурам с _bump медиана 0.013,
    // p75 0.038, p95 0.14 (net385). 1 - gloss дал бы 0.86-1.0 почти всем; корень растягивает
    // диапазон (p50 -> 0.89, p95 -> 0.62). Окончательно - глазами в DG.
    return std::clamp(1.f - std::sqrt(std::max(gloss, 0.f)), 0.2f, 1.f);
}

bool compute_texture(const std::string& name, Span dds, Span thm_bytes, Span bump_dds, bool bump_missing,
    unsigned max_side, B3Texture& out, std::string& error)
{
    out = {};
    DdsInfo info;
    if (!parse_dds(dds, info, error))
        return false;
    if (info.cube)
    {
        error = "cube";
        return false;
    }
    ThmInfo thm;
    const bool has_thm = thm_bytes.data && parse_thm(thm_bytes, thm, error);
    if (thm_bytes.data && !has_thm)
        return false;

    const u32 level = dds_pick_mip(info, max_side);
    DdsMip mip;
    std::vector<u8> rgba;
    if (!dds_mip(dds, info, level, mip) || !decode_mip(info, mip, rgba, error))
    {
        if (error.empty())
            error = "DDS: no mip";
        return false;
    }

    // Альфа учитывается, только если её объявил .thm (как рендер выбирает альфа-тест и смешивание);
    // без .thm - если она есть в формате. BC1 без .thm - непрозрачная.
    const bool use_alpha = has_thm ? thm.has_alpha() : info.has_alpha;
    const size_t n = size_t(mip.width) * mip.height;
    double sum[3]{}, all[3]{}, alpha = 0;
    size_t opaque = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const u8* p = &rgba[i * 4];
        const u8 a = use_alpha ? p[3] : 255;
        alpha += a / 255.0;
        const double c[3] = { srgb_to_linear(p[0]), srgb_to_linear(p[1]), srgb_to_linear(p[2]) };
        for (int k = 0; k < 3; ++k)
            all[k] += c[k];
        if (a >= 128)
        {
            ++opaque;
            for (int k = 0; k < 3; ++k)
                sum[k] += c[k];
        }
    }
    const double* src = opaque ? sum : all; // вся прозрачная - среднее по всем текселям
    const double div = double(opaque ? opaque : n);
    for (int k = 0; k < 3; ++k)
        out.albedo[k] = float(src[k] / div);
    out.alpha = float(alpha / double(n));
    out.opacity = float(double(opaque) / double(n));

    u32 hash = 2166136261u;
    const u64 size = dds.size;
    hash = fnv1a(hash, &size, sizeof(size));
    hash = fnv1a(hash, dds.data, std::min<size_t>(dds.size, 148));
    hash = fnv1a(hash, mip.bytes.data, mip.bytes.size);
    if (thm_bytes.data)
        hash = fnv1a(hash, thm_bytes.data, thm_bytes.size);

    out.gloss = def_gloss;
    if (bump_dds.data)
    {
        DdsInfo binfo;
        DdsMip bmip;
        std::vector<u8> brgba;
        std::string berror;
        if (parse_dds(bump_dds, binfo, berror) && dds_mip(bump_dds, binfo, dds_pick_mip(binfo, max_side), bmip) &&
            decode_mip(binfo, bmip, brgba, berror))
        {
            double g = 0;
            const size_t bn = size_t(bmip.width) * bmip.height;
            for (size_t i = 0; i < bn; ++i)
            {
                const double x = brgba[i * 4] / 255.0; // S.gloss = Nu.x * Nu.x (sload.h)
                g += x * x;
            }
            out.gloss = float(g / double(bn));
            out.flags |= B3T_BUMP;
            hash = fnv1a(hash, bmip.bytes.data, bmip.bytes.size);
        }
        else
            out.flags |= B3T_BUMP_MISSING;
    }
    else if (bump_missing)
        out.flags |= B3T_BUMP_MISSING;
    out.roughness = roughness_from_gloss(out.gloss);
    out.metalness = 0.f;

    if (use_alpha)
        out.flags |= B3T_THM_ALPHA;
    if (!has_thm)
        out.flags |= B3T_NO_THM;
    if (has_thm && !thm.detail_name.empty())
        out.flags |= B3T_DETAIL;
    if (is_metal_candidate(name, has_thm ? &thm : nullptr))
        out.flags |= B3T_METAL_CANDIDATE;
    out.lighting = u8(has_thm ? thm.material : 0);
    out.lighting_weight = has_thm ? thm.material_weight : 0.f;
    out.format = info.format;
    out.width_log2 = log2u(info.width);
    out.height_log2 = log2u(info.height);
    out.hash = hash;
    return true;
}

TexturesB3 build_textures_b3(const std::vector<std::string>& names, const ReadFile& read,
    const TexturesOptions& options, TexturesStats& stats)
{
    const auto t0 = std::chrono::steady_clock::now();
    stats = {};
    stats.files = u32(names.size());

    // Проход 1: .thm всех; имена, на которые ссылаются как на bump, - не диффузные.
    struct Item
    {
        std::vector<u8> thm;
        bool has_thm{};
        ThmInfo info;
        bool diffuse{};
        bool built{};
        B3Texture t{};
        std::string error;
    };
    std::vector<Item> items(names.size());
    run_parallel(names.size(), options.threads, [&](size_t k) {
        Item& it = items[k];
        std::string error;
        it.has_thm = read(names[k] + ".thm", it.thm) && parse_thm({ it.thm.data(), it.thm.size() }, it.info, error);
    });
    std::set<std::string> bumps;
    for (const Item& it : items)
        if (it.has_thm && !it.info.bump_name.empty())
        {
            const std::string b = normalize_texture_name(it.info.bump_name);
            bumps.insert(b);
            bumps.insert(b + "#");
        }

    // Проход 2: диффузные.
    run_parallel(names.size(), options.threads, [&](size_t k) {
        Item& it = items[k];
        const ThmInfo* thm = it.has_thm ? &it.info : nullptr;
        it.diffuse = is_diffuse_texture(names[k], thm) && !bumps.count(names[k]);
        if (!it.diffuse)
            return;
        std::vector<u8> dds, bump;
        if (!read(names[k] + ".dds", dds))
        {
            it.error = "no .dds";
            return;
        }
        bool bump_missing = false;
        if (thm && !thm->bump_name.empty() && !read(normalize_texture_name(thm->bump_name) + ".dds", bump))
            bump_missing = true, bump.clear();
        const Span thm_span = it.has_thm ? Span{ it.thm.data(), it.thm.size() } : Span{};
        const Span bump_span = bump.empty() ? Span{} : Span{ bump.data(), bump.size() };
        it.built = compute_texture(names[k], { dds.data(), dds.size() }, thm_span, bump_span, bump_missing,
            options.max_side, it.t, it.error);
    });

    // Сборка по возрастанию имени - файл одинаковый при любом числе потоков.
    std::vector<size_t> order(names.size());
    for (size_t k = 0; k < order.size(); ++k)
        order[k] = k;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return names[a] < names[b]; });

    TexturesB3 b3;
    for (size_t k : order)
    {
        Item& it = items[k];
        if (!it.diffuse)
        {
            ++stats.skipped_bump;
            continue;
        }
        if (!it.built)
        {
            if (it.error == "cube")
                ++stats.skipped_cube;
            else
            {
                ++stats.failed;
                if (stats.errors.size() < 32)
                    stats.errors.push_back(names[k] + ": " + it.error);
            }
            continue;
        }
        it.t.name = u32(b3.names.size());
        b3.names += names[k];
        b3.names.push_back('\0');
        b3.records.push_back(it.t);

        const u32 f = it.t.flags;
        stats.with_alpha += (f & B3T_THM_ALPHA) != 0;
        stats.with_bump += (f & B3T_BUMP) != 0;
        stats.bump_missing += (f & B3T_BUMP_MISSING) != 0;
        stats.no_thm += (f & B3T_NO_THM) != 0;
        stats.metal_candidates += (f & B3T_METAL_CANDIDATE) != 0;
        stats.with_detail += (f & B3T_DETAIL) != 0;
        ++stats.by_format[it.t.format];
    }
    stats.records = u32(b3.records.size());
    b3.header.version = b3_textures_version;
    b3.header.count = stats.records;
    b3.header.roughness_mapping = b3_roughness_mapping;
    stats.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return b3;
}

const char* texture_name(const TexturesB3& b3, const B3Texture& t)
{
    return t.name < b3.names.size() ? b3.names.c_str() + t.name : "";
}

const B3Texture* find_texture(const TexturesB3& b3, const std::string& name)
{
    const auto it = std::lower_bound(b3.records.begin(), b3.records.end(), name,
        [&](const B3Texture& t, const std::string& n) { return std::strcmp(texture_name(b3, t), n.c_str()) < 0; });
    if (it == b3.records.end() || name != texture_name(b3, *it))
        return nullptr;
    return &*it;
}

std::vector<u8> write_textures_b3(const TexturesB3& b3)
{
    std::vector<u8> out, body;
    put(body, &b3.header, sizeof(b3.header));
    put_chunk(out, B3T_HEADER, body);

    body.clear();
    const u32 count = u32(b3.records.size());
    put(body, &count, 4);
    put(body, b3.records.data(), b3.records.size() * sizeof(B3Texture));
    put_chunk(out, B3T_RECORDS, body);

    body.assign(b3.names.begin(), b3.names.end());
    put_chunk(out, B3T_NAMES, body);
    return out;
}

bool read_textures_b3(Span file, TexturesB3& out, std::string& error)
{
    out = {};
    const Span h = find_chunk(file, B3T_HEADER);
    if (!h.data || h.size < sizeof(B3TexturesHeader))
    {
        error = "textures.b3: no header";
        return false;
    }
    std::memcpy(&out.header, h.data, sizeof(B3TexturesHeader));
    if (out.header.version != b3_textures_version)
    {
        error = "textures.b3: version " + std::to_string(out.header.version) + ", expected " +
            std::to_string(b3_textures_version);
        return false;
    }
    const Span r = find_chunk(file, B3T_RECORDS);
    const Span n = find_chunk(file, B3T_NAMES);
    if (!r.data || r.size < 4 || !n.data)
    {
        error = "textures.b3: no records or names";
        return false;
    }
    u32 count;
    std::memcpy(&count, r.data, 4);
    if (4 + size_t(count) * sizeof(B3Texture) != r.size || count != out.header.count)
    {
        error = "textures.b3: records size mismatch";
        return false;
    }
    out.records.resize(count);
    std::memcpy(out.records.data(), r.data + 4, size_t(count) * sizeof(B3Texture));
    out.names.assign(reinterpret_cast<const char*>(n.data), n.size);
    for (size_t k = 0; k < out.records.size(); ++k)
    {
        const B3Texture& t = out.records[k];
        if (t.name >= out.names.size() || !std::memchr(out.names.data() + t.name, 0, out.names.size() - t.name))
        {
            error = "textures.b3: name out of pool";
            return false;
        }
        if (k && std::strcmp(texture_name(out, out.records[k - 1]), texture_name(out, t)) >= 0)
        {
            error = "textures.b3: records not sorted";
            return false;
        }
    }
    return true;
}
} // namespace xray::assets
