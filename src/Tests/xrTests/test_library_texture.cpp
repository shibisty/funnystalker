// mm9 (doc/library_plan.md LW3e): текстуры мира библиотеки для рендера - xrCore/common/LibraryTexture.hpp.
// Независимый тест (без tests.h): только стандартная библиотека.
#include "doctest/doctest.h"

#include "Core/xrCore/common/LibraryTexture.hpp"

#include "library_texture_test_data.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace lib = xray::library;
namespace td = library_texture_test_data;

namespace
{
void put32(std::vector<std::uint8_t>& file, std::size_t at, std::uint32_t v)
{
    for (int k = 0; k < 4; ++k)
        file[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(v >> (8 * k));
}

// DDS с уровнями подряд: format - TEX_BC1 (DXT1), TEX_BC3 (DXT5) или TEX_BC7 (заголовок DX10, формат 98).
std::vector<std::uint8_t> dds(int format, std::uint32_t w, std::uint32_t h, std::uint32_t mips, const std::vector<std::uint8_t>& blocks)
{
    std::vector<std::uint8_t> file(format == lib::TEX_BC7 ? 148 : 128, 0);
    std::memcpy(file.data(), "DDS ", 4);
    put32(file, 4, 124);
    put32(file, 12, h);
    put32(file, 16, w);
    put32(file, 28, mips);
    put32(file, 76, 32);
    put32(file, 80, 4);
    std::memcpy(file.data() + 84, format == lib::TEX_BC1 ? "DXT1" : format == lib::TEX_BC3 ? "DXT5" : format == lib::TEX_BC5 ? "ATI2" : "DX10", 4);
    put32(file, 108, 0x1000);
    if (format == lib::TEX_BC7)
    {
        put32(file, 128, 98);
        put32(file, 132, 3);
        put32(file, 140, 1);
    }
    file.insert(file.end(), blocks.begin(), blocks.end());
    return file;
}

// Картинка w x h точек: плавный переход цвета и альфа пятном в середине (или сплошная).
std::vector<lib::Rgba> picture(std::uint32_t w, std::uint32_t h, bool hole)
{
    std::vector<lib::Rgba> px(static_cast<std::size_t>(w) * h);
    for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x)
        {
            lib::Rgba& p = px[static_cast<std::size_t>(y) * w + x];
            p.r = static_cast<std::uint8_t>(40 + 180 * x / w);
            p.g = static_cast<std::uint8_t>(60 + 120 * y / h);
            p.b = static_cast<std::uint8_t>(200 - 150 * (x + y) / (w + h));
            const bool inside = x > w / 4 && x < w * 3 / 4 && y > h / 4 && y < h * 3 / 4;
            p.a = hole && inside ? 0 : 255;
        }
    return px;
}

// Блоки формата из точек (нашим кодировщиком) - чтобы собрать файл для make_texture.
std::vector<std::uint8_t> blocks_of(int format, const std::vector<lib::Rgba>& px, std::uint32_t w, std::uint32_t h)
{
    std::vector<std::uint8_t> out;
    lib::encode_level(format, px, w, h, out);
    return out;
}

int worst(const lib::Rgba& a, const unsigned char* b)
{
    return std::max({ std::abs(a.r - b[0]), std::abs(a.g - b[1]), std::abs(a.b - b[2]), std::abs(a.a - b[3]) });
}
} // namespace

TEST_CASE("library texture: blocks are decoded as the reference decoder does - BC7 to the bit, BC1 and BC3 within one step (mm9)")
{
    lib::Rgba px[16];
    int worst7 = 0, worst3 = 0, worst1 = 0;
    bool modes[8] = {};
    for (std::size_t k = 0; k < sizeof(td::bc7_blocks) / 16; ++k)
    {
        const unsigned char* block = td::bc7_blocks + k * 16;
        for (int m = 0; m < 8; ++m)
            if ((block[0] & ((1 << (m + 1)) - 1)) == (1 << m))
                modes[m] = true;
        lib::bc::decode_block(lib::TEX_BC7, block, px);
        for (int i = 0; i < 16; ++i)
            worst7 = std::max(worst7, worst(px[i], td::bc7_pixels + k * 64 + static_cast<std::size_t>(i) * 4));
    }
    for (std::size_t k = 0; k < sizeof(td::bc3_blocks) / 16; ++k)
    {
        lib::bc::decode_block(lib::TEX_BC3, td::bc3_blocks + k * 16, px);
        for (int i = 0; i < 16; ++i)
            worst3 = std::max(worst3, worst(px[i], td::bc3_pixels + k * 64 + static_cast<std::size_t>(i) * 4));
    }
    for (std::size_t k = 0; k < sizeof(td::bc1_blocks) / 8; ++k)
    {
        lib::bc::decode_block(lib::TEX_BC1, td::bc1_blocks + k * 8, px);
        for (int i = 0; i < 16; ++i)
            worst1 = std::max(worst1, worst(px[i], td::bc1_pixels + k * 64 + static_cast<std::size_t>(i) * 4));
    }
    for (int m = 0; m < 8; ++m)
        CHECK(modes[m]); // образцы покрывают все режимы BC7
    CHECK(worst7 == 0);
    CHECK(worst3 <= 1);
    CHECK(worst1 <= 1);
}

TEST_CASE("library texture: a DDS head is read, and what is not a flat BC1 / BC3 / BC7 texture is refused (mm9)")
{
    const std::vector<std::uint8_t> one(lib::bc_bytes(lib::TEX_BC1, 16, 8), 0);
    std::vector<std::uint8_t> chain(lib::bc_bytes(lib::TEX_BC3, 16, 16) + lib::bc_bytes(lib::TEX_BC3, 8, 8) + lib::bc_bytes(lib::TEX_BC3, 4, 4), 0);
    lib::DdsInfo d;
    std::vector<std::uint8_t> f = dds(lib::TEX_BC1, 16, 8, 1, one);
    REQUIRE(lib::read_dds(f.data(), f.size(), d));
    CHECK(d.format == lib::TEX_BC1);
    CHECK(d.width == 16);
    CHECK(d.height == 8);
    CHECK(d.mips == 1);
    CHECK(d.data == 128);

    f = dds(lib::TEX_BC3, 16, 16, 3, chain);
    REQUIRE(lib::read_dds(f.data(), f.size(), d));
    CHECK(d.format == lib::TEX_BC3);
    CHECK(d.mips == 3);
    f.resize(f.size() - 1); // последний уровень обрезан - уровней в файле два
    REQUIRE(lib::read_dds(f.data(), f.size(), d));
    CHECK(d.mips == 2);
    put32(f, 28, 0); // «уровней 0» - один
    REQUIRE(lib::read_dds(f.data(), f.size(), d));
    CHECK(d.mips == 1);

    f = dds(lib::TEX_BC7, 8, 8, 1, std::vector<std::uint8_t>(lib::bc_bytes(lib::TEX_BC7, 8, 8), 0));
    REQUIRE(lib::read_dds(f.data(), f.size(), d));
    CHECK(d.format == lib::TEX_BC7);
    CHECK(d.data == 148);

    std::vector<std::uint8_t> bad = f;
    put32(bad, 128, 83); // mm21: BC5 - рельеф
    REQUIRE(lib::read_dds(bad.data(), bad.size(), d));
    CHECK(d.format == lib::TEX_BC5);
    put32(bad, 128, 95); // BC6H
    CHECK_FALSE(lib::read_dds(bad.data(), bad.size(), d));
    bad = f;
    put32(bad, 140, 6); // массив
    CHECK_FALSE(lib::read_dds(bad.data(), bad.size(), d));
    bad = dds(lib::TEX_BC1, 16, 8, 1, one);
    put32(bad, 112, 0x200); // куб
    CHECK_FALSE(lib::read_dds(bad.data(), bad.size(), d));
    bad = dds(lib::TEX_BC1, 16, 8, 1, one);
    std::memcpy(bad.data() + 84, "DXT3", 4);
    CHECK_FALSE(lib::read_dds(bad.data(), bad.size(), d));
    bad = dds(lib::TEX_BC1, 16, 8, 1, one);
    bad.resize(bad.size() - 1); // и первого уровня нет целиком
    CHECK_FALSE(lib::read_dds(bad.data(), bad.size(), d));
    bad = dds(lib::TEX_BC1, 16, 8, 1, one);
    put32(bad, 80, 0x40); // не сжатая
    CHECK_FALSE(lib::read_dds(bad.data(), bad.size(), d));
    const char text[] = "DDS /t/wall/t/wall/t/wall";
    CHECK_FALSE(lib::read_dds(reinterpret_cast<const std::uint8_t*>(text), sizeof(text), d));
    CHECK_FALSE(lib::read_dds(nullptr, 0, d));
}

TEST_CASE("library texture: a picture packed into blocks comes back close to itself (mm9)")
{
    for (int format : { lib::TEX_BC1, lib::TEX_BC3 })
    {
        const std::vector<lib::Rgba> px = picture(32, 16, format == lib::TEX_BC3);
        const std::vector<std::uint8_t> blocks = blocks_of(format, px, 32, 16);
        REQUIRE(blocks.size() == lib::bc_bytes(format, 32, 16));
        std::vector<lib::Rgba> back;
        std::uint32_t w = 0, h = 0;
        lib::decode_reduced(format, blocks.data(), 32, 16, 1, back, w, h);
        REQUIRE(w == 32);
        REQUIRE(h == 16);
        double err = 0.0;
        int worst_alpha = 0;
        for (std::size_t i = 0; i < px.size(); ++i)
        {
            err += std::abs(px[i].r - back[i].r) + std::abs(px[i].g - back[i].g) + std::abs(px[i].b - back[i].b);
            worst_alpha = std::max(worst_alpha, std::abs(px[i].a - back[i].a));
        }
        CHECK(err / static_cast<double>(px.size() * 3) < 4.5); // три канала меняются в разные стороны: в среднем 3-4 ступени из 255
        CHECK(worst_alpha == 0);                               // 0 и 255 - концы альфы блока, точно
    }
}

TEST_CASE("library texture: a file becomes a picture no bigger than asked, with all its levels, BC1 without alpha and BC3 with it (mm9)")
{
    lib::TextureImage im;
    std::string error;

    // 64 x 64 без альфы, один уровень -> 16 x 16: уменьшение вчетверо (точка на блок), уровни 16, 8, 4
    std::vector<lib::Rgba> px = picture(64, 64, false);
    std::vector<std::uint8_t> f = dds(lib::TEX_BC1, 64, 64, 1, blocks_of(lib::TEX_BC1, px, 64, 64));
    REQUIRE(lib::make_texture(f.data(), f.size(), 16, im, error));
    CHECK(im.format == lib::TEX_BC1);
    CHECK_FALSE(im.alpha);
    CHECK(im.width == 16);
    CHECK(im.height == 16);
    REQUIRE(im.mips.size() == 3);
    CHECK(im.mips[0].size() == lib::bc_bytes(lib::TEX_BC1, 16, 16));
    CHECK(im.mips[2].size() == lib::bc_bytes(lib::TEX_BC1, 4, 4));
    CHECK(im.bytes() == im.mips[0].size() + im.mips[1].size() + im.mips[2].size());
    // цвета уменьшенной картинки - те же, что у исходной в тех же местах
    std::vector<lib::Rgba> little;
    std::uint32_t w = 0, h = 0;
    lib::decode_reduced(im.format, im.mips[0].data(), 16, 16, 1, little, w, h);
    for (std::uint32_t y = 2; y < 16; y += 5)
        for (std::uint32_t x = 2; x < 16; x += 5)
        {
            const lib::Rgba& a = little[static_cast<std::size_t>(y) * 16 + x];
            const lib::Rgba& b = px[static_cast<std::size_t>(y * 4 + 2) * 64 + x * 4 + 2];
            CHECK(std::abs(a.r - b.r) < 32);
            CHECK(std::abs(a.g - b.g) < 32);
            CHECK(std::abs(a.b - b.b) < 32);
        }

    // та же, но просят не меньше, чем она есть: остаётся 64 x 64, уровней 5 (64 ... 4)
    REQUIRE(lib::make_texture(f.data(), f.size(), 512, im, error));
    CHECK(im.width == 64);
    CHECK(im.mips.size() == 5);
    // уменьшение в 8 раз - читается каждый второй блок: 64 -> 8
    REQUIRE(lib::make_texture(f.data(), f.size(), 8, im, error));
    CHECK(im.width == 8);
    CHECK(im.height == 8);
    CHECK(im.mips.size() == 2);

    // с дырой в альфе: BC3; прозрачные точки не красят соседей при уменьшении
    px = picture(64, 32, true);
    for (lib::Rgba& p : px)
        if (!p.a)
            p.r = p.g = p.b = 255; // под прозрачным - белое: в цвет уровней попасть не должно
    f = dds(lib::TEX_BC3, 64, 32, 1, blocks_of(lib::TEX_BC3, px, 64, 32));
    REQUIRE(lib::make_texture(f.data(), f.size(), 32, im, error));
    CHECK(im.format == lib::TEX_BC3);
    CHECK(im.alpha);
    CHECK(im.width == 32);
    CHECK(im.height == 16);
    CHECK(im.mips.size() == 3); // 32x16, 16x8, 8x4
    lib::decode_reduced(im.format, im.mips[2].data(), 8, 4, 1, little, w, h);
    bool seen_clear = false, seen_solid = false;
    for (const lib::Rgba& p : little)
    {
        seen_clear = seen_clear || p.a < 64;
        seen_solid = seen_solid || p.a > 200;
        if (p.a > 0)
            CHECK(p.r < 235); // не побелело
    }
    CHECK(seen_clear);
    CHECK(seen_solid);

    // в файле есть свои уровни: берётся самый мелкий, который не меньше нужного (здесь 16 x 16 из 32, 16, 8)
    std::vector<std::uint8_t> chain = blocks_of(lib::TEX_BC1, picture(32, 32, false), 32, 32);
    std::vector<lib::Rgba> red(16 * 16);
    for (lib::Rgba& p : red)
        p = lib::Rgba{ 250, 10, 10, 255 }; // второй уровень файла - красный: по нему видно, что взят он
    const std::vector<std::uint8_t> second = blocks_of(lib::TEX_BC1, red, 16, 16), third = blocks_of(lib::TEX_BC1, picture(8, 8, false), 8, 8);
    chain.insert(chain.end(), second.begin(), second.end());
    chain.insert(chain.end(), third.begin(), third.end());
    f = dds(lib::TEX_BC1, 32, 32, 3, chain);
    REQUIRE(lib::make_texture(f.data(), f.size(), 16, im, error));
    CHECK(im.width == 16);
    lib::decode_reduced(im.format, im.mips[0].data(), 16, 16, 1, little, w, h);
    CHECK(little[40].r > 230);
    CHECK(little[40].g < 30);

    // размеры не степени двойки и не кратные 4: край повторяется до кратного 4
    f = dds(lib::TEX_BC1, 20, 10, 1, std::vector<std::uint8_t>(lib::bc_bytes(lib::TEX_BC1, 20, 10), 0x55));
    REQUIRE(lib::make_texture(f.data(), f.size(), 64, im, error));
    CHECK(im.width == 20);
    CHECK(im.height == 12);
    CHECK(im.mips.size() == 1); // 10 x 6 уже не кратно 4

    // BC7 читается тем же путём
    f = dds(lib::TEX_BC7, 16, 16, 1, std::vector<std::uint8_t>(td::bc7_blocks, td::bc7_blocks + 16 * 16));
    REQUIRE(lib::make_texture(f.data(), f.size(), 8, im, error));
    CHECK(im.width == 8);

    const char text[] = "DDS /t/wall/t/wall/t/wall";
    CHECK_FALSE(lib::make_texture(reinterpret_cast<const std::uint8_t*>(text), sizeof(text), 64, im, error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("library texture: a relief map stays two numbers a point (mm21)")
{
    lib::TextureImage im;
    std::string error;
    const std::vector<lib::Rgba> px = picture(32, 32, false);
    const std::vector<std::uint8_t> l32 = blocks_of(lib::TEX_BC5, px, 32, 32);
    CHECK(l32.size() == lib::bc_bytes(lib::TEX_BC5, 32, 32));
    lib::Rgba back[16];
    lib::bc::decode_block(lib::TEX_BC5, l32.data() + 16 * 9, back); // второй ряд блоков, второй в нём
    for (int i = 0; i < 16; ++i)
    {
        const lib::Rgba& want = px[static_cast<std::size_t>((4 + i / 4) * 32 + 4 + i % 4)];
        CHECK(std::abs(int(back[i].r) - int(want.r)) <= 2);
        CHECK(std::abs(int(back[i].g) - int(want.g)) <= 2);
        CHECK(int(back[i].a) == 255);
    }
    // один уровень: остальные делаются здесь, тоже BC5
    std::vector<std::uint8_t> f = dds(lib::TEX_BC5, 32, 32, 1, l32);
    REQUIRE(lib::make_texture(f.data(), f.size(), 16, im, error));
    CHECK(im.format == lib::TEX_BC5);
    CHECK_FALSE(im.alpha);
    CHECK(im.width == 16);
    REQUIRE(im.mips.size() == 3);
    CHECK(im.mips[2].size() == 16);
    // своя цепочка - как есть
    std::vector<std::uint8_t> chain = l32;
    const std::vector<std::uint8_t> l16 = blocks_of(lib::TEX_BC5, picture(16, 16, false), 16, 16), l8 = blocks_of(lib::TEX_BC5, picture(8, 8, false), 8, 8),
                                    l4 = blocks_of(lib::TEX_BC5, picture(4, 4, false), 4, 4);
    chain.insert(chain.end(), l16.begin(), l16.end());
    chain.insert(chain.end(), l8.begin(), l8.end());
    chain.insert(chain.end(), l4.begin(), l4.end());
    f = dds(lib::TEX_BC5, 32, 32, 4, chain);
    REQUIRE(lib::make_texture(f.data(), f.size(), 16, im, error));
    CHECK(im.format == lib::TEX_BC5);
    CHECK(im.mips[0] == l16);
    CHECK(im.mips[2] == l4);
}

TEST_CASE("library texture: a file that has the wanted levels itself gives them as they are, block for block (mm10)")
{
    lib::TextureImage im;
    std::string error;
    // 32, 16, 8, 4 - полная цепочка: декомпилятор пишет все уровни игры ниже предела набора
    const std::vector<std::uint8_t> l32 = blocks_of(lib::TEX_BC1, picture(32, 32, false), 32, 32), l16 = blocks_of(lib::TEX_BC1, picture(16, 16, false), 16, 16),
                                    l8 = blocks_of(lib::TEX_BC1, picture(8, 8, false), 8, 8), l4 = blocks_of(lib::TEX_BC1, picture(4, 4, false), 4, 4);
    std::vector<std::uint8_t> chain = l32;
    chain.insert(chain.end(), l16.begin(), l16.end());
    chain.insert(chain.end(), l8.begin(), l8.end());
    chain.insert(chain.end(), l4.begin(), l4.end());
    std::vector<std::uint8_t> f = dds(lib::TEX_BC1, 32, 32, 4, chain);
    REQUIRE(lib::make_texture(f.data(), f.size(), 16, im, error));
    CHECK(im.format == lib::TEX_BC1);
    CHECK(im.width == 16);
    REQUIRE(im.mips.size() == 3);
    CHECK(im.mips[0] == l16); // те же байты
    CHECK(im.mips[1] == l8);
    CHECK(im.mips[2] == l4);
    REQUIRE(lib::make_texture(f.data(), f.size(), 4096, im, error)); // просят больше, чем есть: вся цепочка файла
    CHECK(im.width == 32);
    REQUIRE(im.mips.size() == 4);
    CHECK(im.mips[0] == l32);
    REQUIRE(lib::make_texture(f.data(), f.size(), 4, im, error)); // один блок - тоже как есть
    CHECK(im.width == 4);
    REQUIRE(im.mips.size() == 1);
    CHECK(im.mips[0] == l4);

    // BC7 остаётся BC7 (массивы видеокарты бывают и такими): блоки не раскрываются
    std::vector<std::uint8_t> seven(td::bc7_blocks, td::bc7_blocks + 4 * 16);
    seven.insert(seven.end(), td::bc7_blocks + 4 * 16, td::bc7_blocks + 5 * 16);
    f = dds(lib::TEX_BC7, 8, 8, 2, seven);
    REQUIRE(lib::make_texture(f.data(), f.size(), 512, im, error));
    CHECK(im.format == lib::TEX_BC7);
    CHECK(im.alpha);
    REQUIRE(im.mips.size() == 2);
    CHECK(im.mips[0].size() == 64);
    CHECK(std::memcmp(im.mips[1].data(), td::bc7_blocks + 4 * 16, 16) == 0);

    // цепочка в файле коротка (нет уровня 4 x 4) - картинка делается здесь, со всеми уровнями
    std::vector<std::uint8_t> cut = l32;
    cut.insert(cut.end(), l16.begin(), l16.end());
    cut.insert(cut.end(), l8.begin(), l8.end());
    f = dds(lib::TEX_BC1, 32, 32, 3, cut);
    REQUIRE(lib::make_texture(f.data(), f.size(), 16, im, error));
    CHECK(im.width == 16);
    CHECK(im.mips.size() == 3);
    CHECK(im.mips[2].size() == lib::bc_bytes(lib::TEX_BC1, 4, 4));
}

TEST_CASE("library texture: what is cut out by alpha does not thin out on smaller levels (mm10)")
{
    // «листва»: непрозрачна каждая четвёртая точка по обеим осям - покрытие 1/16; усреднение 2 x 2 даёт альфу 64 там,
    // где точка была, - ниже порога 90, и без выравнивания на втором уровне не осталось бы ничего
    const std::uint32_t side = 64;
    std::vector<lib::Rgba> px(static_cast<std::size_t>(side) * side);
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 0; x < side; ++x)
            px[static_cast<std::size_t>(y) * side + x] = lib::Rgba{ 40, 160, 30, static_cast<std::uint8_t>(x % 4 == 1 && y % 4 == 2 ? 255 : 0) };
    CHECK(lib::alpha_coverage(px, 90, 1.0) == doctest::Approx(1.0 / 16.0));
    std::vector<lib::Rgba> half;
    lib::halve(px, side, side, half);
    CHECK(lib::alpha_coverage(half, 90, 1.0) == 0.0); // вот оно
    lib::keep_coverage(half, 90, 1.0 / 16.0);
    CHECK(lib::alpha_coverage(half, 90, 1.0) >= 1.0 / 16.0);
    CHECK(lib::alpha_coverage(half, 90, 1.0) <= 0.26); // точек с альфой на уровне - четверть: больше стать не может

    // пёстрая альфа: усреднение собирает её к середине и покрытие растёт - выравнивание возвращает его к исходному
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 0; x < side; ++x)
            px[static_cast<std::size_t>(y) * side + x].a = static_cast<std::uint8_t>((x * x * 31 + y * y * 17 + x * y * 7 + x * 5) % 256);
    const double want = lib::alpha_coverage(px, 90, 1.0);
    lib::halve(px, side, side, half);
    lib::keep_coverage(half, 90, want);
    CHECK(lib::alpha_coverage(half, 90, 1.0) >= want);
    CHECK(lib::alpha_coverage(half, 90, 1.0) < want + 0.05);

    // весь путь: у каждого уровня готовой картинки покрытие не меньше, чем у первого (с запасом на сжатие альфы)
    for (std::uint32_t y = 0; y < side; ++y)
        for (std::uint32_t x = 0; x < side; ++x)
            px[static_cast<std::size_t>(y) * side + x].a = static_cast<std::uint8_t>(x % 4 == 1 && y % 4 == 2 ? 255 : 0);
    const std::vector<std::uint8_t> f = dds(lib::TEX_BC3, side, side, 1, blocks_of(lib::TEX_BC3, px, side, side));
    lib::TextureImage im;
    std::string error;
    REQUIRE(lib::make_texture(f.data(), f.size(), side, im, error));
    REQUIRE(im.format == lib::TEX_BC3);
    REQUIRE(im.mips.size() == 5);
    std::vector<lib::Rgba> level;
    std::uint32_t w = 0, h = 0;
    for (std::size_t m = 0; m < im.mips.size(); ++m)
    {
        lib::decode_reduced(im.format, im.mips[m].data(), side >> m, side >> m, 1, level, w, h);
        CHECK(lib::alpha_coverage(level, 90, 1.0) >= 0.05);
    }
    // без альфы вырезать нечего: BC1, как было
    for (lib::Rgba& p : px)
        p.a = 255;
    const std::vector<std::uint8_t> g = dds(lib::TEX_BC1, side, side, 1, blocks_of(lib::TEX_BC1, px, side, side));
    REQUIRE(lib::make_texture(g.data(), g.size(), side, im, error));
    CHECK(im.format == lib::TEX_BC1);
}

TEST_CASE("library texture: layers of arrays are handed out by format and size, within the memory allowed (mm9)")
{
    const auto image = [](int format, std::uint32_t side)
    {
        lib::TextureImage im;
        im.format = format;
        im.width = im.height = side;
        for (std::uint32_t s = side; s >= 4; s /= 2)
            im.mips.emplace_back(lib::bc_bytes(format, s, s), std::uint8_t(0));
        return im;
    };
    lib::TextureArrays arrays;
    const lib::TextureImage a = image(lib::TEX_BC1, 64), b = image(lib::TEX_BC3, 64), c = image(lib::TEX_BC1, 32);
    int array = -1, layer = -1;
    bool created = false;
    REQUIRE(arrays.place(1, a, array, layer, created));
    CHECK(created);
    CHECK(array == 0);
    CHECK(layer == 0);
    REQUIRE(arrays.place(2, a, array, layer, created));
    CHECK_FALSE(created); // тот же массив, следующий слой
    CHECK(array == 0);
    CHECK(layer == 1);
    CHECK_FALSE(arrays.place(2, a, array, layer, created)); // уже лежит
    REQUIRE(arrays.place(3, b, array, layer, created));     // другой формат - другой массив
    CHECK(created);
    CHECK(array == 1);
    REQUIRE(arrays.place(4, c, array, layer, created)); // другой размер - третий
    CHECK(array == 2);
    CHECK(arrays.arrays().size() == 3);
    CHECK(arrays.arrays()[0].layers == 8);
    CHECK(arrays.arrays()[0].mips == 5);
    CHECK(arrays.textures() == 4);
    CHECK(arrays.bytes() == 8 * a.bytes() + 8 * b.bytes() + 8 * c.bytes());

    // первый массив заполнен - заводится второй такого же вида, вдвое больше
    for (int t = 10; t < 16; ++t)
        REQUIRE(arrays.place(t, a, array, layer, created));
    CHECK(array == 0);
    CHECK(layer == 7);
    REQUIRE(arrays.place(16, a, array, layer, created));
    CHECK(created);
    CHECK(array == 3);
    CHECK(arrays.arrays()[3].layers == 16);
    // освобождённый слой отдаётся следующей
    REQUIRE(arrays.release(11));
    CHECK_FALSE(arrays.release(11));
    REQUIRE(arrays.place(17, a, array, layer, created));
    CHECK(array == 0);
    CHECK(layer == 3);
    CHECK_FALSE(created);

    // память: новый массив не заводится сверх разрешённого, а в заведённые класть можно
    arrays.budget = arrays.bytes();
    const lib::TextureImage d = image(lib::TEX_BC3, 128);
    CHECK_FALSE(arrays.place(20, d, array, layer, created));
    CHECK(arrays.place(21, b, array, layer, created));
    // большой слой: массив не больше chunk (mm24: и меньше 8 слоёв)
    lib::TextureArrays big;
    big.chunk = 4 * d.bytes();
    for (int t = 0; t < 9; ++t)
        REQUIRE(big.place(t, d, array, layer, created));
    CHECK(big.arrays().size() == 3);
    CHECK(big.arrays()[1].layers == 4);
    big.clear();
    CHECK(big.bytes() == 0);
    CHECK(big.textures() == 0);
}

TEST_CASE("library texture: a layer changes its size, empty arrays give their memory to others (mm24)")
{
    const auto image = [](std::uint32_t side)
    {
        lib::TextureImage im;
        im.format = lib::TEX_BC7;
        im.width = im.height = side;
        for (std::uint32_t s = side; s >= 4; s /= 2)
            im.mips.emplace_back(lib::bc_bytes(lib::TEX_BC7, s, s), std::uint8_t(0));
        return im;
    };
    const lib::TextureImage small = image(64), big = image(256);
    lib::TextureArrays arrays;
    arrays.least = 64 * small.bytes();
    arrays.chunk = 4 * big.bytes();
    arrays.budget = 64 * small.bytes() + 4 * big.bytes();
    int array = -1, layer = -1;
    bool created = false;
    REQUIRE(arrays.place(1, small, array, layer, created));
    CHECK(arrays.arrays()[0].layers == 64); // мелкие - помногу сразу
    // та же текстура крупнее: новое место, прежнее свободно
    REQUIRE(arrays.place(1, big, array, layer, created, 0, 0, true));
    CHECK(created);
    CHECK(array == 1);
    CHECK(arrays.textures() == 1);
    CHECK(arrays.arrays()[0].used == 0);
    for (int t = 2; t < 5; ++t)
        REQUIRE(arrays.place(t, big, array, layer, created));
    CHECK(arrays.take_dropped().empty());
    // массив полон, бюджет выбран: пустой массив мелких уходит, но его памяти мало на четыре слоя - берётся сколько есть
    arrays.budget += big.bytes() - small.bytes();
    REQUIRE(arrays.place(5, big, array, layer, created));
    CHECK(array == 0); // номер ушедшего занят снова - отпускать его рендеру не надо
    CHECK(arrays.take_dropped().empty());
    CHECK(arrays.arrays()[0].layers >= 1);
    CHECK(arrays.bytes() <= arrays.budget);
    while (arrays.place(static_cast<int>(arrays.textures()) + 1, big, array, layer, created)) {}
    const int count = static_cast<int>(arrays.textures());
    CHECK(count >= 5);
    // не нашлось места - прежняя остаётся
    const lib::TextureImage huge = image(1024);
    CHECK_FALSE(arrays.place(1, huge, array, layer, created, 0, 0, true));
    CHECK(static_cast<int>(arrays.textures()) == count);
    // кого отпустить: никто не простаивает - некого
    CHECK(arrays.room(big, [](int) { return std::int64_t(-1); }).empty());
    // место того же вида - самая давняя
    const std::vector<int> one = arrays.room(big, [](int t) { return t == 3 ? std::int64_t(9) : t == 2 ? std::int64_t(4) : std::int64_t(-1); });
    CHECK(one == std::vector<int>{ 3 });
    // другого вида - целый массив, в котором нужных нет
    const std::vector<int> whole = arrays.room(small, [](int t) { return t >= 1 && t <= 4 ? std::int64_t(t) : std::int64_t(-1); });
    CHECK(whole.size() == 4);
    for (const int t : whole)
        REQUIRE(arrays.release(t));
    REQUIRE(arrays.place(100, small, array, layer, created));
    CHECK(array == 1);
    CHECK(arrays.bytes() <= arrays.budget);
}
