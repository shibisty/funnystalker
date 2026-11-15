// NET_Packet - основа всех сообщений модели 17a. Здесь закрепляется то, на
// что опирается будущий кодек (R1): порядок и ширина полей, строки, конец
// пакета. Пакет - 16 КБ, поэтому в куче.
#include "tests.h"

#include "Core/xrCore/net_utils.h"

#include <memory>

TEST_CASE("NET_Packet: scalars round-trip in write order")
{
    const auto P = std::make_unique<NET_Packet>();
    P->w_begin(0x1234);
    P->w_u8(0xAB);
    P->w_u16(0xBEEF);
    P->w_u32(0xDEADBEEF);
    P->w_s32(-42);
    P->w_float(3.5f);

    u16 type = 0;
    P->r_begin(type);
    CHECK(type == 0x1234);
    CHECK(P->r_u8() == 0xAB);
    CHECK(P->r_u16() == 0xBEEF);
    CHECK(P->r_u32() == 0xDEADBEEFu);
    CHECK(P->r_s32() == -42);
    CHECK(P->r_float() == doctest::Approx(3.5f));
    CHECK(P->r_eof());
}

TEST_CASE("NET_Packet: sizes are exact")
{
    const auto P = std::make_unique<NET_Packet>();
    P->w_begin(1);       // 2 bytes
    P->w_u8(1);          // 1
    P->w_u32(2);         // 4
    P->w_stringZ("abc"); // 3 + terminator
    CHECK(P->B.count == 2 + 1 + 4 + 4);
}

TEST_CASE("NET_Packet: stringZ round-trip, empty string included")
{
    const auto P = std::make_unique<NET_Packet>();
    P->w_begin(7);
    P->w_stringZ("stalker");
    P->w_stringZ("");
    P->w_u8(9);

    u16 type = 0;
    P->r_begin(type);
    string64 a{}, b{};
    P->r_stringZ_s(a, sizeof(a));
    P->r_stringZ_s(b, sizeof(b));
    CHECK(xr_strcmp(a, "stalker") == 0);
    CHECK(b[0] == 0);
    CHECK(P->r_u8() == 9);
    CHECK(P->r_eof());
}

TEST_CASE("NET_Packet: r_elapsed counts what is left")
{
    const auto P = std::make_unique<NET_Packet>();
    P->w_begin(3);
    P->w_u32(1);
    P->w_u16(2);
    u16 type = 0;
    P->r_begin(type);
    CHECK(P->r_elapsed() == 6);
    P->r_u32();
    CHECK(P->r_elapsed() == 2);
}
