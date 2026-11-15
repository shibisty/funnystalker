// net193 (R5): разделы ПДА (mp/protocol/pda.h) - кодирование в байты раздела,
// разрезание на куски и сборка. Строгие флаги mp/ (см. test_mp_core.cpp).
#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "tests.h"

#include "Core/xrCore/net_utils.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include "Game/xrGame/mp/protocol/pda.h"

#include <memory>
#include <random>

using namespace mp;
using namespace mp::protocol;

namespace
{
struct Rng
{
    std::mt19937 gen{ 193 };

    u32 below(u32 n)
    {
        return static_cast<u32>(gen() % n);
    }

    bool coin()
    {
        return below(2) != 0;
    }

    ObjectId id()
    {
        return object_id(static_cast<u16>(below(65536)));
    }

    float real()
    {
        return static_cast<float>(below(100000)) / 2.f - 25000.f;
    }

    Fvector vec()
    {
        Fvector v;
        v.set(real(), real(), real());
        return v;
    }

    shared_str text(u32 max_len = 24)
    {
        const u32 len = below(max_len + 1);
        xr_string s;
        for (u32 i = 0; i < len; ++i)
            s += static_cast<char>('a' + below(26));
        return shared_str(s.c_str());
    }

    xr_vector<u8> blob(u32 max_len)
    {
        xr_vector<u8> b(below(max_len + 1));
        for (u8& x : b)
            x = static_cast<u8>(below(256));
        return b;
    }
};

// ------------------------------------------------------------------ случайные разделы

PdaPlayer random_player(Rng& r)
{
    return { static_cast<u32>(r.gen()), r.id(), static_cast<u32>(r.gen()) };
}

PdaTrade random_trade(Rng& r)
{
    PdaTrade t;
    if (r.below(4) == 0)
        return t; // не торгует
    t.partner = object_id(static_cast<u16>(r.below(0xfffe)));
    t.prices.resize(r.below(40));
    for (PdaPrice& p : t.prices)
        p = { r.id(), r.coin(), static_cast<u32>(r.gen()) };
    return t;
}

PdaStats random_stats(Rng& r)
{
    PdaStats s;
    s.stats.resize(r.below(PdaStats::max_stats + 1));
    for (shared_str& v : s.stats)
        v = r.text();
    s.monster_back = r.text();
    s.monster_icon = r.text();
    s.favorite_weapon = r.text();
    s.achievements.resize(r.below(20));
    for (PdaAchievement& a : s.achievements)
        a = { r.text(), r.coin() };
    return s;
}

PdaMap random_map(Rng& r)
{
    PdaMap m;
    m.spots.resize(r.below(30));
    for (PdaSpot& s : m.spots)
    {
        s.id = r.id();
        s.spot = r.text();
        s.state = r.blob(200);
        s.level = r.text();
        s.pos = r.vec();
    }
    return m;
}

PdaPositions random_positions(Rng& r)
{
    PdaPositions p;
    p.spots.resize(r.below(30));
    for (PdaPosition& s : p.spots)
        s = { r.id(), r.text(), r.vec(), r.text() };
    return p;
}

PdaTasks random_tasks(Rng& r)
{
    PdaTasks t;
    t.tasks.resize(r.below(12));
    for (PdaTask& task : t.tasks)
        task.state = r.blob(2000);
    t.active.resize(r.below(PdaTasks::max_active + 1));
    for (shared_str& id : t.active)
        id = r.text();
    return t;
}

PdaNews random_news(Rng& r)
{
    PdaNews n;
    n.items.resize(r.below(PdaNews::max_items + 1));
    for (PdaNewsItem& item : n.items)
        item.state = r.blob(300);
    n.first = r.below(1000);
    n.total = n.first + static_cast<u32>(n.items.size()) + r.below(3);
    return n;
}

// Раздел -> байты -> раздел; обрезанный и удлинённый - не читаются.
template <PdaSectionMessage M, class Make>
void check_section_round_trip(Make make, u32 iterations = 60)
{
    Rng r;
    for (u32 i = 0; i < iterations; ++i)
    {
        const M original = make(r);
        xr_vector<u8> bytes;
        REQUIRE(encode(original, bytes));
        CHECK(encoded_size(original) == bytes.size());

        M decoded{};
        REQUIRE(decode(bytes.data(), u32(bytes.size()), decoded));
        CHECK(decoded == original);

        for (u32 size = 0; size < bytes.size(); size += 1 + size / 8)
        {
            M broken{};
            CHECK_FALSE(decode(bytes.data(), size, broken));
        }

        bytes.push_back(0);
        M extra{};
        CHECK_FALSE(decode(bytes.data(), u32(bytes.size()), extra));
    }
}

xr_vector<u8> pattern(u32 size)
{
    xr_vector<u8> data(size);
    for (u32 i = 0; i < size; ++i)
        data[i] = static_cast<u8>(i * 7 + i / 251);
    return data;
}

// Куски через пакет, как по сети.
PdaChunk through_packet(const PdaChunk& c)
{
    auto P = std::make_unique<NET_Packet>();
    REQUIRE(write(*P, c));
    P->r_pos = 0;
    PdaChunk out;
    REQUIRE(read(*P, out));
    return out;
}
} // namespace

// ------------------------------------------------------------------ разделы

TEST_CASE("pda: sections round-trip through bytes")
{
    check_section_round_trip<PdaPlayer>(random_player);
    check_section_round_trip<PdaTrade>(random_trade);
    check_section_round_trip<PdaStats>(random_stats);
    check_section_round_trip<PdaMap>(random_map, 30);
    check_section_round_trip<PdaPositions>(random_positions);
    check_section_round_trip<PdaTasks>(random_tasks, 30);
    check_section_round_trip<PdaNews>(random_news);
}

TEST_CASE("pda: every section message knows its section")
{
    static_assert(PdaPlayer::section == PdaSection::player);
    static_assert(PdaTrade::section == PdaSection::trade);
    static_assert(PdaStats::section == PdaSection::stats);
    static_assert(PdaMap::section == PdaSection::map);
    static_assert(PdaPositions::section == PdaSection::pos);
    static_assert(PdaTasks::section == PdaSection::tasks);
    static_assert(PdaNews::section == PdaSection::news);
    for (u8 i = 0; i < pda_section_count; ++i)
        CHECK(std::strcmp(section_name(static_cast<PdaSection>(i)), "?") != 0);
    CHECK_FALSE(wire_valid(static_cast<PdaSection>(pda_section_count)));
}

TEST_CASE("pda wire format: player and trade keep the net166/net167 layout")
{
    PdaPlayer p{ 12345, object_id(77), 500 };
    xr_vector<u8> b;
    REQUIRE(encode(p, b));
    REQUIRE(b.size() == 10);
    IReader r(b.data(), b.size());
    CHECK(r.r_u32() == 12345);
    CHECK(r.r_u16() == 77);
    CHECK(r.r_u32() == 500);

    PdaTrade t;
    t.partner = object_id(9);
    t.prices = {
        { object_id(3),  true, 40 },
        { object_id(4), false, 50 }
    };
    b.clear();
    REQUIRE(encode(t, b));
    IReader tr(b.data(), b.size());
    CHECK(tr.r_u16() == 9);
    CHECK(tr.r_u32() == 2);
    CHECK(tr.r_u16() == 3);
    CHECK(tr.r_u8() == 1);
    CHECK(tr.r_u32() == 40);
    CHECK(tr.r_u16() == 4);
    CHECK(tr.r_u8() == 0);
    CHECK(tr.r_u32() == 50);
    CHECK(tr.eof());
}

TEST_CASE("pda: section invariants are checked on both sides")
{
    PdaNews n;
    n.total = 3;
    n.first = 2;
    n.items.resize(2); // новостей больше, чем в реестре после first
    xr_vector<u8> b;
    CHECK_FALSE(encode(n, b));
    CHECK(b.empty());

    PdaTrade t; // без собеседника - без цен
    t.prices.resize(1);
    CHECK_FALSE(encode(t, b));

    PdaStats s;
    s.stats.resize(PdaStats::max_stats + 1);
    CHECK_FALSE(encode(s, b));
    CHECK(b.empty());
}

TEST_CASE("pda: encode appends and rolls back only its own bytes")
{
    xr_vector<u8> b = { 1, 2, 3 };
    REQUIRE(encode(PdaPlayer{ 1, ObjectId::none, 2 }, b));
    CHECK(b.size() == 13);
    CHECK(b[0] == 1);

    PdaNews bad;
    bad.first = 1; // first > total
    CHECK_FALSE(encode(bad, b));
    CHECK(b.size() == 13);
}

// ------------------------------------------------------------------ куски

TEST_CASE("pda: split and assemble sections of any size")
{
    const u32 max = PdaChunk::max_chunk_bytes;
    for (u32 size : { 0u, 1u, max - 1, max, max + 1, 3 * max + 5, 5 * max })
    {
        CAPTURE(size);
        const xr_vector<u8> data = pattern(size);
        const xr_vector<PdaChunk> chunks = split_section(PdaSection::tasks, data);
        REQUIRE(chunks.size() == pda_chunks_for(size));
        CHECK(chunks.size() == (size ? (size + max - 1) / max : 1));

        PdaAssembly in;
        for (size_t i = 0; i < chunks.size(); ++i)
        {
            const PdaChunk c = through_packet(chunks[i]);
            CHECK(c.section == PdaSection::tasks);
            const PdaAssembly::Push got = in.push(c);
            CHECK(got == (i + 1 == chunks.size() ? PdaAssembly::Push::complete : PdaAssembly::Push::partial));
        }
        CHECK(in.data() == data);
    }
}

TEST_CASE("pda: assembly drops chunks that do not fit and recovers on chunk 0")
{
    const xr_vector<u8> data = pattern(2 * PdaChunk::max_chunk_bytes + 100);
    const xr_vector<PdaChunk> chunks = split_section(PdaSection::map, data);
    REQUIRE(chunks.size() == 3);

    PdaAssembly in;
    CHECK(in.push(chunks[1]) == PdaAssembly::Push::dropped); // без начала

    CHECK(in.push(chunks[0]) == PdaAssembly::Push::partial);
    CHECK(in.push(chunks[2]) == PdaAssembly::Push::dropped); // пропущен кусок 1
    CHECK(in.push(chunks[1]) == PdaAssembly::Push::dropped); // сборка сброшена

    CHECK(in.push(chunks[0]) == PdaAssembly::Push::partial);
    PdaChunk shorter = chunks[1];
    shorter.data.pop_back(); // не той длины
    CHECK(in.push(shorter) == PdaAssembly::Push::dropped);

    CHECK(in.push(chunks[0]) == PdaAssembly::Push::partial);
    PdaChunk other = chunks[1];
    other.size += 1; // другой раздел
    CHECK(in.push(other) == PdaAssembly::Push::dropped);

    PdaChunk liar = chunks[0];
    liar.chunks = 5; // число кусков не сходится с размером
    CHECK(in.push(liar) == PdaAssembly::Push::dropped);

    // Новый раздел посреди старого: кусок 0 начинает заново.
    CHECK(in.push(chunks[0]) == PdaAssembly::Push::partial);
    CHECK(in.push(chunks[0]) == PdaAssembly::Push::partial);
    CHECK(in.push(chunks[1]) == PdaAssembly::Push::partial);
    CHECK(in.push(chunks[2]) == PdaAssembly::Push::complete);
    CHECK(in.data() == data);

    // После сборки следующий кусок не нулевой - не к месту.
    CHECK(in.push(chunks[1]) == PdaAssembly::Push::dropped);
}

TEST_CASE("pda: whole section - encode, split, send, assemble, decode")
{
    Rng r;
    PdaMap m;
    m.spots.resize(400); // больше одного куска
    for (PdaSpot& s : m.spots)
    {
        s.id = r.id();
        s.spot = r.text(40);
        s.state = r.blob(60);
        s.level = r.text(12);
        s.pos = r.vec();
    }
    xr_vector<u8> bytes;
    REQUIRE(encode(m, bytes));
    const xr_vector<PdaChunk> chunks = split_section(PdaMap::section, bytes);
    REQUIRE(chunks.size() > 1);

    PdaAssembly in;
    PdaAssembly::Push last = PdaAssembly::Push::dropped;
    for (const PdaChunk& c : chunks)
        last = in.push(through_packet(c));
    REQUIRE(last == PdaAssembly::Push::complete);

    PdaMap decoded;
    REQUIRE(decode(in.data().data(), u32(in.data().size()), decoded));
    CHECK(decoded == m);
}

TEST_CASE("pda: chunk with an unknown section is not read")
{
    PdaChunk c;
    c.section = PdaSection::stats;
    c.size = 1;
    c.data = { 42 };
    auto P = std::make_unique<NET_Packet>();
    REQUIRE(write(*P, c));
    P->B.data[0] = pda_section_count; // первое поле - раздел
    P->r_pos = 0;
    PdaChunk out;
    CHECK_FALSE(read(*P, out));
}
