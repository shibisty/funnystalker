// net1435 (пакет 2): сжатие и контрольные суммы xrCore.
//
// LZ-Хаффман (_compressLZ) - сжатые блоки файлов уровней и архивов; lzo (rtc_*) - пакеты сети и сейвы;
// ppmd - обновления объектов сервера (только 32 бита, см. кейс); crc32 - имена и проверка файлов. Проверяется главное свойство: сжал - разжал -
// получил те же байты, и запись в поток блоком со сжатием читается обратно тем же IReader.
#include "tests.h"

#include "Core/xrCore/Compression/ppmd_compressor.h"
#include "Core/xrCore/Compression/rt_compressor.h"
#include "Core/xrCore/FS.h"
#include "Core/xrCore/lzhuf.h"
#include "Core/xrCore/xr_token.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace
{
// Три вида данных: текст конфига (сжимается хорошо), один байт подряд (предел сжатия), шум (не сжимается).
std::vector<u8> text_bytes(size_t size)
{
    static const char sample[] = "[wpn_ak74]:weapon_base\r\ncost = 1500\r\nweight = 3.5\r\nvisual = weapons\\ak74\\wpn_ak74\r\n";
    std::vector<u8> bytes(size);
    for (size_t i = 0; i < size; ++i)
        bytes[i] = static_cast<u8>(sample[i % (sizeof(sample) - 1)]);
    return bytes;
}

std::vector<u8> same_bytes(size_t size)
{
    return std::vector<u8>(size, u8(0x5A));
}

std::vector<u8> noise_bytes(size_t size)
{
    std::vector<u8> bytes(size);
    u32 state = 0x12345678u;
    for (size_t i = 0; i < size; ++i)
    {
        state = state * 1664525u + 1013904223u;
        bytes[i] = static_cast<u8>(state >> 24);
    }
    return bytes;
}

struct sample
{
    const char* name;
    std::vector<u8> bytes;
};

std::vector<sample> samples()
{
    return {
        {       "one byte",     same_bytes(1) },
        {     "short text",    text_bytes(37) },
        {       "text 10k", text_bytes(10000) },
        { "same byte 5000",  same_bytes(5000) },
        {     "noise 3000", noise_bytes(3000) },
    };
}
} // namespace

TEST_SUITE("core_compress")
{
    TEST_CASE("LZ: compressed data decompresses to the same bytes")
    {
        for (sample& item : samples())
        {
            CAPTURE(item.name);
            u8* packed = nullptr;
            size_t packed_size = 0;
            _compressLZ(&packed, &packed_size, item.bytes.data(), item.bytes.size());
            REQUIRE(packed != nullptr);
            REQUIRE(packed_size > 4);

            // первые четыре байта - исходный размер, младший байт первым
            const u32 stored = u32(packed[0]) | (u32(packed[1]) << 8) | (u32(packed[2]) << 16) | (u32(packed[3]) << 24);
            CHECK(stored == item.bytes.size());

            u8* unpacked = nullptr;
            size_t unpacked_size = 0;
            REQUIRE(_decompressLZ(&unpacked, &unpacked_size, packed, packed_size));
            REQUIRE(unpacked_size == item.bytes.size());
            CHECK(std::memcmp(unpacked, item.bytes.data(), unpacked_size) == 0);

            xr_free(unpacked);
            xr_free(packed);
        }
    }

    TEST_CASE("LZ: repetitive data shrinks, the size limit of the reader is honoured")
    {
        std::vector<u8> source = text_bytes(10000);
        u8* packed = nullptr;
        size_t packed_size = 0;
        _compressLZ(&packed, &packed_size, source.data(), source.size());
        REQUIRE(packed != nullptr);
        CHECK(packed_size < source.size() / 4);

        // читатель, которому обещали не больше 9999 байт, такой блок не принимает
        u8* unpacked = nullptr;
        size_t unpacked_size = 0;
        CHECK_FALSE(_decompressLZ(&unpacked, &unpacked_size, packed, packed_size, 9999));
        CHECK(unpacked == nullptr);
        CHECK(_decompressLZ(&unpacked, &unpacked_size, packed, packed_size, 10000));
        CHECK(unpacked_size == 10000);
        xr_free(unpacked);
        xr_free(packed);
    }

    TEST_CASE("a compressed chunk written to a stream is read back by the same reader")
    {
        std::vector<u8> source = text_bytes(6000);
        u32 plain = 77;

        CMemoryWriter writer;
        writer.w_chunk(1, &plain, sizeof(plain));
        writer.w_chunk(2 | CFS_CompressMark, source.data(), source.size());
        writer.w_chunk(3, &plain, sizeof(plain));
        CHECK(writer.size() < source.size()); // блок действительно сжат

        IReader reader(writer.pointer(), writer.size());
        bool compressed = false;
        CHECK(reader.find_chunk(1, &compressed) == 4);
        CHECK_FALSE(compressed);
        const size_t stored = reader.find_chunk(2, &compressed); // ищется по номеру без признака сжатия
        CHECK(compressed);
        CHECK(stored > 4);
        CHECK(stored < source.size());

        IReader* chunk = reader.open_chunk(2);
        REQUIRE(chunk != nullptr);
        REQUIRE(chunk->length() == source.size()); // читатель блока отдаёт уже разжатые данные
        CHECK(std::memcmp(chunk->pointer(), source.data(), source.size()) == 0);
        chunk->close();

        // блок после сжатого на месте
        CHECK(reader.find_chunk(3, &compressed) == 4);
        CHECK(reader.r_u32() == 77);

        // обход блоков: номер сжатого блока приходит С признаком сжатия, данные - разжатые
        u32 id = 0;
        size_t count = 0;
        for (IReader* it = reader.open_chunk_iterator(id); it; it = reader.open_chunk_iterator(id, it))
        {
            ++count;
            if (count == 2)
            {
                CHECK(id == (2 | CFS_CompressMark));
                CHECK(it->length() == source.size());
            }
        }
        CHECK(count == 3);
    }

    TEST_CASE("lzo (rtc): round trip within the promised buffer size")
    {
        for (sample& item : samples())
        {
            CAPTURE(item.name);
            const u32 size = static_cast<u32>(item.bytes.size());
            const u32 limit = rtc_csize(size);
            CHECK(limit == size + size / 64 + 16 + 3);

            std::vector<u8> packed(limit);
            const size_t packed_size = rtc_compress(packed.data(), packed.size(), item.bytes.data(), size);
            REQUIRE(packed_size > 0);
            REQUIRE(packed_size <= limit); // шум растёт, но в обещанный размер укладывается

            std::vector<u8> unpacked(size + 16, u8(0xCD));
            const size_t unpacked_size = rtc_decompress(unpacked.data(), size, packed.data(), packed_size);
            REQUIRE(unpacked_size == size);
            CHECK(std::memcmp(unpacked.data(), item.bytes.data(), size) == 0);
            CHECK(unpacked[size] == 0xCD); // за концом ничего не тронуто
        }

        std::vector<u8> source = same_bytes(5000);
        std::vector<u8> packed(rtc_csize(5000));
        CHECK(rtc_compress(packed.data(), packed.size(), source.data(), source.size()) < 100);
    }

    TEST_CASE("ppmd: switched off where pointers are not 32-bit; round trip where it works")
    {
        // net1435: тест нашёл две ошибки. Первая исправлена: блокировку ppmd захватывали до её создания - первое же
        // сжатие в процессе обращалось к пустому указателю. Вторая - нет: PPMd var.I хранит указатели в ячейках по
        // 12 байт, а на x64 контекст с двумя указателями занимает 20 - память портится с первого же контекста.
        // Поэтому на x64 ppmd объявлен неподдерживаемым (сервер его не предлагает, вызов - понятный отказ, а не
        // порча памяти), и здесь проверяется только признак. Когда PPMd перенесут на x64, признак станет истиной и
        // заработает проверка ниже.
        CHECK(ppmd_supported == (sizeof(void*) == 4));
        if (!ppmd_supported)
            return;

        for (sample& item : samples())
        {
            CAPTURE(item.name);
            const u32 size = static_cast<u32>(item.bytes.size());
            std::vector<u8> packed(size + 1024);
            const u32 packed_capacity = static_cast<u32>(packed.size());
            const u32 packed_size = ppmd_compress(packed.data(), packed_capacity, item.bytes.data(), size);
            REQUIRE(packed_size > 0);
            REQUIRE(packed_size <= packed_capacity);

            std::vector<u8> unpacked(size + 16, u8(0xCD));
            const u32 unpacked_capacity = size;
            const u32 unpacked_size = ppmd_decompress(unpacked.data(), unpacked_capacity, packed.data(), packed_size);
            REQUIRE(unpacked_size == size);
            CHECK(std::memcmp(unpacked.data(), item.bytes.data(), size) == 0);
            CHECK(unpacked[size] == 0xCD);
        }
    }
}

TEST_SUITE("core_hash")
{
    TEST_CASE("crc32 is the standard CRC-32 and can be continued")
    {
        CHECK(crc32("123456789", 9) == 0xCBF43926u); // контрольное значение CRC-32 (zip, png, ethernet)
        CHECK(crc32("", 0) == 0u);
        CHECK(crc32("a", 1) == 0xE8B7BE43u);

        // сумма по частям равна сумме целого
        const char text[] = "gamedata/configs/system.ltx";
        const u32 length = static_cast<u32>(sizeof(text) - 1);
        const u32 whole = crc32(text, length);
        const u32 head = crc32(text, 9);
        CHECK(crc32(text + 9, length - 9, head) == whole);
        CHECK(crc32(text, length, 0) == whole);
    }

    TEST_CASE("path_crc32 ignores slashes")
    {
        CHECK(path_crc32("gamedata/configs/system.ltx", 27) == crc32("gamedataconfigssystem.ltx", 25));
        CHECK(path_crc32("abc", 3) == crc32("abc", 3));
        CHECK(path_crc32("///", 3) == crc32("", 0));
        // регистр не приводится: это разные суммы
        CHECK(path_crc32("Abc", 3) != path_crc32("abc", 3));
    }

    TEST_CASE("strhash is computed at compile time")
    {
        static_assert(strhash("") == 5385u);
        static_assert(strhash("a") == 5385u * 33u + 97u);
        static_assert("weapon"_hash == strhash("weapon"));
        static_assert("weapon"_hash != "Weapon"_hash);
        CHECK(strhash(std::string("weapon")) == "weapon"_hash);
    }

    TEST_CASE("xr_token: name by id and id by name")
    {
        const xr_token modes[] = {
            {        "single", 1 },
            {    "deathmatch", 2 },
            { "Artefact Hunt", 5 },
            {         nullptr, 0 }
        };

        CHECK(std::string(get_token_name(modes, 2)) == "deathmatch");
        CHECK(std::string(get_token_name(modes, 5)) == "Artefact Hunt");
        CHECK(std::string(get_token_name(modes, 99)) == ""); // нет такого номера - пустая строка, не nullptr

        CHECK(get_token_id(modes, "single") == 1);
        CHECK(get_token_id(modes, "DEATHMATCH") == 2); // имя без учёта регистра
        CHECK(get_token_id(modes, "artefact hunt") == 5);
        CHECK(get_token_id(modes, "missing") == -1);
    }

    TEST_CASE("_valid rejects NaN, infinity and denormals; _min/_max/_abs on integers")
    {
        CHECK(_valid(0.f));
        CHECK(_valid(-0.f));
        CHECK(_valid(1.5f));
        CHECK(_valid(-1e30f));
        CHECK_FALSE(_valid(std::numeric_limits<float>::quiet_NaN()));
        CHECK_FALSE(_valid(std::numeric_limits<float>::infinity()));
        CHECK_FALSE(_valid(-std::numeric_limits<float>::infinity()));
        CHECK_FALSE(_valid(std::numeric_limits<float>::denorm_min()));
        CHECK(_valid(1.0));
        CHECK_FALSE(_valid(std::numeric_limits<double>::quiet_NaN()));
        CHECK_FALSE(_valid(std::numeric_limits<double>::infinity()));

        // для целых со знаком - свои варианты без ветвления
        CHECK(_min(s32(-5), s32(7)) == -5);
        CHECK(_max(s32(-5), s32(7)) == 7);
        CHECK(_min(s32(7), s32(7)) == 7);
        CHECK(_min(s16(-300), s16(200)) == -300);
        CHECK(_max(s8(-3), s8(-4)) == -3);
        CHECK(_max(s64(1) << 40, s64(5)) == (s64(1) << 40));
        CHECK(_abs(s32(-9)) == 9);
        CHECK(_abs(s16(-9)) == 9);
        CHECK(_min(2.5f, 1.5f) == 1.5f);
        CHECK(_max(u32(3), u32(4000000000u)) == 4000000000u);
    }
}
