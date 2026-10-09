#pragma once
// net426 (RT3, doc/render_plan.md «Тесты рендера»): сравнение снимков целей r__step (net355) - без движка, для
// xrTests и консоли r__step_compare. Снимок - DDS с FourCC 113 (RGBA16F, D3DFMT_A16B16G16R16F), как его пишет
// step_write_dds (r2_R_render.cpp): заголовок 128 байт, дальше пиксели строками без выравнивания.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace xray::render::logic
{
// half (IEEE 754 binary16) -> float, без зависимостей от F16C
[[nodiscard]] inline float half_to_float(std::uint16_t h) noexcept
{
    const std::uint32_t sign = std::uint32_t(h & 0x8000u) << 16;
    std::uint32_t exp = (h >> 10) & 0x1fu;
    std::uint32_t mant = h & 0x3ffu;
    std::uint32_t bits;
    if (exp == 0x1f) // inf / nan
        bits = sign | 0x7f800000u | (mant << 13);
    else if (exp == 0)
    {
        if (mant == 0)
            bits = sign; // ноль
        else
        {
            // денормализованное: нормализовать
            exp = 127 - 15 + 1;
            while (!(mant & 0x400u))
            {
                mant <<= 1;
                --exp;
            }
            mant &= 0x3ffu;
            bits = sign | (exp << 23) | (mant << 13);
        }
    }
    else
        bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
    float f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

struct StepImage
{
    std::uint32_t width{};
    std::uint32_t height{};
    const std::uint16_t* pixels{}; // RGBA16F, width * height * 4 половинок; указывает в переданные данные
};

// Разобрать снимок r__step. false - не тот формат или обрезан
[[nodiscard]] inline bool parse_step_dds(const void* data, std::size_t size, StepImage& out) noexcept
{
    constexpr std::size_t header = 128;
    if (!data || size < header)
        return false;
    std::uint32_t h[32];
    std::memcpy(h, data, sizeof(h));
    if (h[0] != 0x20534444u || h[1] != 124 || h[19] != 32 || !(h[20] & 0x4u) || h[21] != 113)
        return false;
    const std::uint64_t w = h[4], hh = h[3];
    if (!w || !hh)
        return false;
    const std::uint64_t need = header + w * hh * 8;
    if (size < need)
        return false;
    out.width = std::uint32_t(w);
    out.height = std::uint32_t(hh);
    out.pixels = reinterpret_cast<const std::uint16_t*>(static_cast<const std::uint8_t*>(data) + header);
    return true;
}

struct ImageDiff
{
    bool size_mismatch{};
    std::uint64_t channels{}; // сравнено каналов
    std::uint64_t over{}; // каналов с разницей больше допуска (и NaN против числа)
    std::uint64_t nan_mismatch{}; // NaN/inf только с одной стороны
    std::uint64_t pixels_over{}; // пикселей, у которых хоть один канал больше допуска
    double max_abs{};
    double mean_abs{};
    double rmse{};
    double psnr{}; // дБ к пику 1.0; одинаковые - +inf
    std::uint32_t worst_x{}, worst_y{}; // где max_abs
    std::uint64_t masked{}; // net433: пикселей вне маски (не сравнивались)
    [[nodiscard]] bool same() const noexcept { return !size_mismatch && over == 0; }
    [[nodiscard]] double pixels_over_fraction(std::uint32_t w, std::uint32_t h) const noexcept
    {
        const double total = double(w) * h - double(masked);
        return total > 0 ? double(pixels_over) / total : 0.0;
    }
};

// Сравнить два снимка RGBA16F поканально. Допуск - относительный: разница больше tolerance * max(1, |a|, |b|)
// (net427: в цели position - координаты в метрах, до тысяч, там абсолютный допуск 0,002 меньше шага half; у
// цвета и света значения ~0..1 - допуск абсолютный). NaN с обеих сторон - равны; inf одного знака - равны
// net433: mask_a/mask_b (необязательные, того же размера) - пиксель сравнивается, только если хоть в одной маске
// он не нулевой (все 4 канала). Для цели color G-буфера маска - position того же снимка: где G-буфер ничего не
// писал (небо), в color остаток прошлых кадров - содержимое не определено
[[nodiscard]] inline bool step_pixel_written(const StepImage& m, std::uint64_t p) noexcept
{
    const std::uint16_t* px = m.pixels + p * 4;
    // +0 и -0 - ноль
    return ((px[0] | px[1] | px[2] | px[3]) & 0x7fffu) != 0;
}

[[nodiscard]] inline ImageDiff compare_rgba16f(const StepImage& a, const StepImage& b, float tolerance,
    const StepImage* mask_a = nullptr, const StepImage* mask_b = nullptr) noexcept
{
    ImageDiff d;
    if (a.width != b.width || a.height != b.height || !a.pixels || !b.pixels)
    {
        d.size_mismatch = true;
        return d;
    }
    const auto mask_ok = [&](const StepImage* m) { return m && m->pixels && m->width == a.width && m->height == a.height; };
    const StepImage* ma = mask_ok(mask_a) ? mask_a : nullptr;
    const StepImage* mb = mask_ok(mask_b) ? mask_b : nullptr;
    double sum = 0, sum_sq = 0;
    const std::uint64_t n = std::uint64_t(a.width) * a.height;
    for (std::uint64_t p = 0; p < n; ++p)
    {
        if ((ma || mb) && !(ma && step_pixel_written(*ma, p)) && !(mb && step_pixel_written(*mb, p)))
        {
            ++d.masked;
            continue;
        }
        bool pixel_over = false;
        for (int c = 0; c < 4; ++c)
        {
            const std::uint16_t ha = a.pixels[p * 4 + c], hb = b.pixels[p * 4 + c];
            ++d.channels;
            if (ha == hb)
                continue;
            const float fa = half_to_float(ha), fb = half_to_float(hb);
            const bool fin_a = std::isfinite(fa), fin_b = std::isfinite(fb);
            if (!fin_a || !fin_b)
            {
                // оба NaN или одинаковая бесконечность - равны (разные биты NaN)
                if ((std::isnan(fa) && std::isnan(fb)) || (!fin_a && !fin_b && !std::isnan(fa) && !std::isnan(fb) && fa == fb))
                    continue;
                ++d.nan_mismatch;
                ++d.over;
                pixel_over = true;
                continue;
            }
            const double diff = std::fabs(double(fa) - double(fb));
            sum += diff;
            sum_sq += diff * diff;
            if (diff > d.max_abs)
            {
                d.max_abs = diff;
                d.worst_x = std::uint32_t(p % a.width);
                d.worst_y = std::uint32_t(p / a.width);
            }
            const double scale = std::fmax(1.0, std::fmax(std::fabs(double(fa)), std::fabs(double(fb))));
            if (diff > double(tolerance) * scale)
            {
                ++d.over;
                pixel_over = true;
            }
        }
        d.pixels_over += pixel_over ? 1 : 0;
    }
    d.mean_abs = d.channels ? sum / double(d.channels) : 0.0;
    const double mse = d.channels ? sum_sq / double(d.channels) : 0.0;
    d.rmse = std::sqrt(mse);
    d.psnr = mse > 0 ? 10.0 * std::log10(1.0 / mse) : std::numeric_limits<double>::infinity();
    return d;
}
} // namespace xray::render::logic
