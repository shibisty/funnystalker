#pragma once
// net224: перепись кадра - чистые функции статистики (без движка, проверяются
// в xrTests: test_frame_census.cpp). Сама перепись - xrCore/frame_census.h.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

namespace frame_census_math
{
struct Summary
{
    float avg{};
    float med{};
    float p95{};
    float max{};
};

// Процентиль по ближайшему рангу в отсортированном массиве.
[[nodiscard]] inline float percentile_sorted(const std::vector<float>& sorted, float p) noexcept
{
    if (sorted.empty())
        return 0.f;
    const float rank = std::ceil(p * float(sorted.size()));
    const std::size_t index = rank < 1.f ? 0 : std::min(sorted.size() - 1, std::size_t(rank) - 1);
    return sorted[index];
}

// values - значения по кадрам окна; zeros - сколько кадров окна прошло до
// появления ведра (в них значение 0).
[[nodiscard]] inline Summary summarize(std::vector<float> values, std::size_t zeros)
{
    Summary s;
    const std::size_t n = values.size() + zeros;
    if (!n)
        return s;
    values.insert(values.end(), zeros, 0.f);
    std::sort(values.begin(), values.end());
    double sum = 0.0;
    for (const float v : values)
        sum += v;
    s.avg = float(sum / double(n));
    s.med = percentile_sorted(values, 0.5f);
    s.p95 = percentile_sorted(values, 0.95f);
    s.max = values.back();
    return s;
}

// Имя типа из typeid(...).name() без "class "/"struct " и пространств имён:
// "class xray::render::R4::CKinematicsAnimated" -> "CKinematicsAnimated".
[[nodiscard]] inline std::string_view short_name(std::string_view name) noexcept
{
    for (const std::string_view prefix : { std::string_view("class "), std::string_view("struct ") })
        if (name.substr(0, prefix.size()) == prefix)
            name.remove_prefix(prefix.size());
    // Шаблонные аргументы не режем: "::" внутри "<...>" не трогаем.
    std::size_t depth = 0, cut = 0;
    for (std::size_t i = 0; i + 1 < name.size(); ++i)
    {
        if (name[i] == '<')
            ++depth;
        else if (name[i] == '>' && depth)
            --depth;
        else if (!depth && name[i] == ':' && name[i + 1] == ':')
            cut = i + 2;
    }
    return name.substr(cut);
}
} // namespace frame_census_math
