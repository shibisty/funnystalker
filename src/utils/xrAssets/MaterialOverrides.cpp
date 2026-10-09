// net387 (B3.4.3): см. MaterialOverrides.h.
#include "MaterialOverrides.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace xray::assets
{
namespace
{
std::string trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a])))
        ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1])))
        --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s)
{
    for (char& c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return s;
}

float srgb_to_linear_f(float c)
{
    c = std::clamp(c, 0.f, 1.f);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

// "roughness 0.1, albedo 0.05 0.05 0.05" -> поля правила.
bool parse_fields(const std::string& text, MaterialRule& r, std::string& error)
{
    std::stringstream parts(text);
    std::string part;
    while (std::getline(parts, part, ','))
    {
        std::istringstream in(trim(part));
        std::string key;
        if (!(in >> key))
            continue;
        key = lower(key);
        const auto number = [&](float& v, float lo, float hi) {
            if (!(in >> v) || v < lo || v > hi)
            {
                error = key + ": expected a number in [" + std::to_string(lo) + ", " + std::to_string(hi) + "]";
                return false;
            }
            return true;
        };
        if (key == "albedo")
        {
            for (float& c : r.albedo)
            {
                if (!number(c, 0.f, 1.f))
                    return false;
                c = srgb_to_linear_f(c);
            }
            r.has_albedo = true;
        }
        else if (key == "roughness")
            r.has_roughness = number(r.roughness, 0.f, 1.f);
        else if (key == "metalness")
            r.has_metalness = number(r.metalness, 0.f, 1.f);
        else if (key == "opacity")
            r.has_opacity = number(r.opacity, 0.f, 1.f);
        else
        {
            error = "unknown field '" + key + "' (albedo, roughness, metalness, opacity)";
            return false;
        }
        if (!error.empty())
            return false;
        std::string rest;
        if (in >> rest)
        {
            error = key + ": extra '" + rest + "'";
            return false;
        }
    }
    return true;
}

u32 fnv1a(const u8* p, size_t n)
{
    u32 h = 2166136261u;
    for (size_t i = 0; i < n; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}
} // namespace

bool mask_match(const std::string& mask, const std::string& name)
{
    // Жадный разбор со звёздочкой (без рекурсии): последняя '*' и позиция, с которой её расширять.
    size_t m = 0, n = 0, star = std::string::npos, star_n = 0;
    while (n < name.size())
    {
        if (m < mask.size() && (mask[m] == '?' || mask[m] == name[n]))
            ++m, ++n;
        else if (m < mask.size() && mask[m] == '*')
            star = m++, star_n = n;
        else if (star != std::string::npos)
            m = star + 1, n = ++star_n;
        else
            return false;
    }
    while (m < mask.size() && mask[m] == '*')
        ++m;
    return m == mask.size();
}

bool parse_material_overrides(Span ltx, MaterialOverrides& out, std::string& error)
{
    out = {};
    out.hash = fnv1a(ltx.data, ltx.size);
    std::string text(reinterpret_cast<const char*>(ltx.data), ltx.size);
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF) // BOM UTF-8
        text.erase(0, 3);
    std::istringstream lines(text);
    std::string line;
    std::vector<MaterialRule>* section = nullptr;
    int number = 0;
    while (std::getline(lines, line))
    {
        ++number;
        if (const size_t c = line.find(';'); c != std::string::npos)
            line.resize(c);
        line = trim(line);
        if (line.empty())
            continue;
        const std::string at = "b3_materials.ltx(" + std::to_string(number) + "): ";
        if (line.front() == '[')
        {
            const size_t close = line.find(']');
            const std::string name = close == std::string::npos ? "" : lower(trim(line.substr(1, close - 1)));
            if (name == "metal")
                section = &out.metal;
            else if (name == "dielectric")
                section = &out.dielectric;
            else if (name == "material")
                section = &out.material;
            else
            {
                error = at + "unknown section '" + line + "' (metal, dielectric, material)";
                return false;
            }
            continue;
        }
        if (!section)
        {
            error = at + "line outside a section";
            return false;
        }
        MaterialRule r;
        r.line = number;
        const size_t eq = line.find('=');
        r.mask = normalize_texture_name(trim(line.substr(0, eq)));
        if (r.mask.empty())
        {
            error = at + "empty texture name";
            return false;
        }
        if (eq != std::string::npos)
        {
            if (section != &out.material)
            {
                error = at + "fields are allowed only in [material]";
                return false;
            }
            std::string field_error;
            if (!parse_fields(line.substr(eq + 1), r, field_error))
            {
                error = at + field_error;
                return false;
            }
        }
        else if (section == &out.material)
        {
            error = at + "[material] needs '= field value, ...'";
            return false;
        }
        section->push_back(r);
    }
    return true;
}

void apply_material_overrides(TexturesB3& b3, const MaterialOverrides& o, OverrideStats& stats)
{
    stats = {};
    const auto apply = [&](const std::vector<MaterialRule>& rules, u32& counter, auto&& change) {
        for (const MaterialRule& r : rules)
        {
            u32 hits = 0;
            for (B3Texture& t : b3.records)
                if (mask_match(r.mask, texture_name(b3, t)))
                {
                    change(r, t);
                    t.flags |= B3T_OVERRIDE;
                    ++hits;
                }
            counter += hits;
            if (!hits)
                stats.unused.push_back(std::to_string(r.line) + "): " + r.mask);
        }
    };
    apply(o.metal, stats.metal, [](const MaterialRule&, B3Texture& t) { t.metalness = 1.f; });
    apply(o.dielectric, stats.dielectric, [](const MaterialRule&, B3Texture& t) { t.metalness = 0.f; });
    apply(o.material, stats.material, [](const MaterialRule& r, B3Texture& t) {
        if (r.has_albedo)
            std::memcpy(t.albedo, r.albedo, sizeof(t.albedo));
        if (r.has_roughness)
            t.roughness = r.roughness;
        if (r.has_metalness)
            t.metalness = r.metalness;
        if (r.has_opacity)
            t.opacity = r.opacity;
    });
    b3.header.overrides_hash = o.hash;
}

std::string material_overrides_template()
{
    return "\xEF\xBB\xBF"
           "; b3_materials.ltx - правки материалов рендера (B3.4.3, doc/assets_plan.md).\r\n"
           "; Читает xrAssetsBuild -textures (затем -levels), движок напрямую не читает.\r\n"
           "; Имя текстуры как в gamedata\\textures без .dds, можно маску: '*' - любые символы, '?' - один.\r\n"
           "; Раздел [metal] удобно собирать отчётом: xrAssetsBuild -report -textures <gamedata>,\r\n"
           "; textures\\textures_b3_report.html - флажки, кнопка \"Сохранить b3_materials.ltx\".\r\n"
           "; Порядок применения: [metal], [dielectric], [material].\r\n"
           "\r\n"
           "[metal]\r\n"
           "; металл (metalness 1), например: mtl\\mtl_barrel_*\r\n"
           "\r\n"
           "[dielectric]\r\n"
           "; не металл (metalness 0) - снять лишнее из [metal], например: mtl\\mtl_barrel_big_rust\r\n"
           "\r\n"
           "[material]\r\n"
           "; полная правка: albedo r g b (sRGB 0..1), roughness, metalness, opacity\r\n"
           "; veh\\veh_niva_glass = roughness 0.1, albedo 0.05 0.05 0.05, opacity 0.2\r\n";
}
} // namespace xray::assets
