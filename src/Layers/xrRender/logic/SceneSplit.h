#pragma once
// net420 (RT1, doc/render_plan.md «Тесты рендера»): доля подпространства (net339) - без движка, для xrTests.
// Дальний каскад солнца строится по частям за N кадров: в кадре с индексом index рисуются только видимые, у
// которых хэш адреса попадает в эту долю. Адрес видимого постоянен, пока объект жив, поэтому за N кадров с
// index 0..N-1 каждое попадает ровно в одну долю.
#include <cstdint>

namespace xray::render::logic
{
// Доля видимого visual при делении на count частей
[[nodiscard]] inline std::uint32_t split_part(const void* visual, std::uint32_t count) noexcept
{
    const std::uint32_t h = std::uint32_t(std::uintptr_t(visual) >> 4) * 2654435761u;
    return (h >> 16) % count;
}

// true - видимое из чужой доли (пропустить); count <= 1 - деления нет
[[nodiscard]] inline bool split_skip(const void* visual, std::uint32_t count, std::uint32_t index) noexcept
{
    return count > 1 && split_part(visual, count) != index;
}
} // namespace xray::render::logic
