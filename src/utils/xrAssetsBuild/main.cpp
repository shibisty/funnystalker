// net378 (B3.1, doc/assets_plan.md): консольный инструмент конвейера ресурсов.
//
//   xrAssetsBuild [ключи] <папка уровня> [<папка уровня> ...]
//   xrAssetsBuild [ключи] -levels <gamedata/levels>     - все уровни в папке
//
// Ключи: -error <м> (0.05) - ошибка прокси; -lock_border - не двигать края видимых; -threads <n>;
// -dry - не писать level.b3 (только цифры). Пишет level.b3 рядом с level.geom и проверяет его
// (чтение и сверка с уровнем). Код возврата: 0 - все уровни собраны, 1 - были ошибки.
//
// SDK (sdk-python) зовёт этот же exe; редактор в игре позже возьмёт библиотеку xrAssets напрямую.
#include "utils/xrAssets/LevelB3.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace xray::assets;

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

bool build_one(const fs::path& dir, const BuildOptions& options, bool dry)
{
    const std::string name = dir.filename().string();
    std::vector<u8> level_bytes, geom_bytes, geomx_bytes;
    if (!read_file(dir / "level", level_bytes) || !read_file(dir / "level.geom", geom_bytes))
    {
        std::printf("! %s: no level / level.geom\n", name.c_str());
        return false;
    }
    const bool has_fast = read_file(dir / "level.geomx", geomx_bytes);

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
    const LevelB3 b3 = build_level_b3(level, geom, has_fast ? &geomx : nullptr, level_bytes.size(), geom_bytes.size(),
        geomx_bytes.size(), options, st);
    std::printf("* %s: %u visuals, proxy for %u (failed %u): %llu -> %llu tris (%.1f%%), max error %.3f m, %.2f s\n",
        name.c_str(), st.visuals, st.proxied, st.failed, (unsigned long long)st.tris,
        (unsigned long long)st.proxy_tris, percent(st.proxy_tris, st.tris), st.max_error, st.seconds);
    for (const auto& [type, t] : st.by_type)
        std::printf("    %-12s %6u visuals  %9llu -> %9llu tris (%.1f%%)\n", type_name(type), t.visuals,
            (unsigned long long)t.tris, (unsigned long long)t.proxy_tris, percent(t.proxy_tris, t.tris));

    // Проверка: то, что записали, читается и сходится с уровнем.
    const std::vector<u8> bytes = write_level_b3(b3);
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

void usage()
{
    std::printf("usage: xrAssetsBuild [-error m] [-lock_border] [-threads n] [-dry] <level dir>... | -levels <dir>\n");
}
} // namespace

int main(int argc, char** argv)
{
    BuildOptions options;
    bool dry = false;
    std::vector<fs::path> dirs;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "-error" && i + 1 < argc)
            options.proxy.error = float(std::atof(argv[++i]));
        else if (a == "-lock_border")
            options.proxy.lock_border = true;
        else if (a == "-threads" && i + 1 < argc)
            options.threads = unsigned(std::atoi(argv[++i]));
        else if (a == "-dry")
            dry = true;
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
        else
            dirs.emplace_back(a);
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
        failed += build_one(d, options, dry) ? 0 : 1;
    if (failed)
        std::printf("! %d level(s) failed\n", failed);
    return failed ? 1 : 0;
}
