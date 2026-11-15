// net186 (R1): mp/protocol - реестр GE_PLAYER_* и кодек сообщений.
// Файл собирается со строгими флагами mp/ (см. test_mp_core.cpp).
#ifdef _MSC_VER
#    pragma warning(push, 2)
#endif
#include "tests.h"

#include "Core/xrCore/net_utils.h"
#ifdef _MSC_VER
#    pragma warning(pop)
#endif

#include "Game/xrGame/mp/protocol/messages.h"
#include "Game/xrGame/mp/protocol/world_fire.h" // net412

#include <memory>
#include <random>

using namespace mp;
using namespace mp::protocol;

namespace
{
// ------------------------------------------------------------------ помощники

std::unique_ptr<NET_Packet> fresh_packet()
{
    return std::make_unique<NET_Packet>(); // 16 КБ - в куче
}

// Пакет из первых size байт другого пакета.
std::unique_ptr<NET_Packet> prefix_of(const NET_Packet& src, u32 size)
{
    auto P = fresh_packet();
    if (size)
        P->construct(src.B.data, size);
    return P;
}

template <class M>
std::unique_ptr<NET_Packet> encode(const M& message)
{
    auto P = fresh_packet();
    REQUIRE(write(*P, message));
    return P;
}

template <class M>
bool decode(NET_Packet& P, M& message)
{
    P.r_pos = 0;
    return read(P, message);
}

struct Rng
{
    std::mt19937 gen{ 186 };

    u32 below(u32 n)
    {
        return static_cast<u32>(gen() % n);
    }

    bool coin()
    {
        return below(2) != 0;
    }

    u8 byte()
    {
        return static_cast<u8>(below(256));
    }

    u16 word()
    {
        return static_cast<u16>(below(65536));
    }

    u32 dword()
    {
        return static_cast<u32>(gen());
    }

    s32 int32()
    {
        return static_cast<s32>(gen());
    }

    float real()
    {
        return static_cast<float>(below(100000)) / 64.f - 500.f;
    }

    ObjectId id()
    {
        return object_id(word());
    }

    shared_str text(u32 max_len = 24)
    {
        const u32 len = below(max_len + 1);
        xr_string s;
        for (u32 i = 0; i < len; ++i)
            s += static_cast<char>('a' + below(26));
        return shared_str(s.c_str());
    }
};

// Случайные сообщения. Поля, которых нет в пакете (зависят от операции),
// остаются по умолчанию - прочитанное должно совпасть целиком.
UseObject random_use(Rng& r)
{
    return { r.id() };
}

DialogSelect random_select(Rng& r)
{
    return { r.text() };
}

DialogView random_view(Rng& r)
{
    DialogView v;
    v.open = r.below(8) != 0;
    if (!v.open)
        return v;
    v.partner = r.id();
    v.no_break = r.coin();
    v.trade = r.coin();
    v.mechanic = r.coin();
    v.topic = r.coin();
    v.answers.resize(r.below(DialogView::max_lines + 1));
    for (TalkLine& line : v.answers)
        line = { r.coin(), r.text(), r.text(64) };
    v.options.resize(r.below(12));
    for (TalkOption& option : v.options)
        option = { r.text(64), r.text(), r.coin() };
    return v;
}

TradeIntent random_trade(Rng& r)
{
    TradeIntent t;
    t.op = r.coin() ? TradeOp::summary : TradeOp::transfer;
    t.this_id = r.id();
    t.partner_id = r.id();
    if (t.op == TradeOp::summary)
    {
        t.money_get = r.dword();
        t.money_put = r.dword();
    }
    else
    {
        t.item = r.id();
        t.buying = r.coin();
        t.for_free = r.coin();
    }
    return t;
}

UpgradeIntent random_upgrade_intent(Rng& r)
{
    UpgradeIntent u;
    u.op = static_cast<UpgradeOp>(r.below(3));
    u.item = r.id();
    u.mechanic = r.id();
    if (u.op == UpgradeOp::install)
        u.upgrade = r.text();
    return u;
}

UpgradeView random_upgrade_view(Rng& r)
{
    UpgradeView v;
    v.item = r.id();
    v.mechanic = r.id();
    v.can_upgrade = r.coin();
    v.condition = r.real();
    v.repair = static_cast<RepairState>(r.below(3));
    v.repair_question = r.text(40);
    v.money = r.dword();
    v.installed.resize(r.below(6));
    for (shared_str& id : v.installed)
        id = r.text();
    v.upgrades.resize(r.below(30));
    for (UpgradeEntry& e : v.upgrades)
        e = { r.text(), r.byte(), r.coin(), r.text(), r.text(8) };
    return v;
}

PresentCmd random_present(Rng& r)
{
    PresentCmd c;
    c.op = static_cast<PresentOp>(1 + r.below(20));
    switch (c.op)
    {
    case PresentOp::hide_indicators:
    case PresentOp::hide_indicators_safe:
    case PresentOp::show_indicators:
    case PresentOp::disable_input:
    case PresentOp::enable_input:         break;
    case PresentOp::show_weapon:          c.flag = r.coin(); break;
    case PresentOp::set_snd_volume:
    case PresentOp::set_actor_direction:  c.f1 = r.real(); break;
    case PresentOp::add_cam_effector:
    case PresentOp::add_pp_effector:
        c.name = r.text();
        c.id = r.int32();
        c.flag = r.coin();
        break;
    case PresentOp::add_cam_effector2:
        c.name = r.text();
        c.id = r.int32();
        c.flag = r.coin();
        c.f1 = r.real();
        break;
    case PresentOp::remove_cam_effector:
    case PresentOp::remove_pp_effector:
    case PresentOp::remove_complex_effector: c.id = r.int32(); break;
    case PresentOp::set_pp_effector_factor:
        c.id = r.int32();
        c.f1 = r.real();
        c.f2 = r.real();
        break;
    case PresentOp::set_pp_effector_factor2:
        c.id = r.int32();
        c.f1 = r.real();
        break;
    case PresentOp::add_complex_effector:
        c.name = r.text();
        c.id = r.int32();
        break;
    case PresentOp::set_actor_position: c.pos = { r.real(), r.real(), r.real() }; break;
    case PresentOp::start_tutorial:
        c.name = r.text();
        c.id = s32(r.below(100000));
        break; // net319, net321
    case PresentOp::stop_tutorial: c.name = r.text(); break;
    }
    return c;
}

PdaChunk random_pda(Rng& r)
{
    PdaChunk c;
    c.section = static_cast<PdaSection>(r.below(pda_section_count));
    c.chunks = static_cast<u16>(1 + r.below(4));
    c.chunk = static_cast<u16>(r.below(c.chunks));
    c.data.resize(r.below(600));
    for (u8& b : c.data)
        b = r.byte();
    c.size = static_cast<u32>(c.data.size()) + r.below(1000);
    return c;
}

// Запись -> чтение -> то же сообщение; размер - как посчитал Sizer; любой
// обрезанный пакет и пакет с лишним байтом не читаются.
template <class M, class Make>
void check_round_trip(Make make, u32 iterations = 200)
{
    Rng r;
    for (u32 i = 0; i < iterations; ++i)
    {
        const M original = make(r);
        const auto P = encode(original);
        CHECK(encoded_size(original) == P->B.count);

        M decoded{};
        REQUIRE(decode(*P, decoded));
        CHECK(decoded == original);

        for (u32 size = 0; size < P->B.count; ++size)
        {
            const auto cut = prefix_of(*P, size);
            M broken{};
            CHECK_FALSE(read(*cut, broken));
        }

        const auto longer = prefix_of(*P, P->B.count);
        longer->w_u8(0);
        M extra{};
        CHECK_FALSE(read(*longer, extra));
    }
}
} // namespace

// ------------------------------------------------------------------ реестр

static_assert(player_msg_count == 14); // net372: world_wind; net415: world_fire
static_assert(event_of<UseObject> == GE_PLAYER_USE_OBJECT);
static_assert(event_of<DialogSelect> == GE_PLAYER_DIALOG_SELECT);
static_assert(event_of<DialogClose> == GE_PLAYER_DIALOG_CLOSE);
static_assert(event_of<DialogView> == GE_PLAYER_DIALOG_VIEW);
static_assert(event_of<PdaChunk> == GE_PLAYER_PDA_STATE);
static_assert(event_of<TradeIntent> == GE_PLAYER_TRADE);
static_assert(event_of<PresentCmd> == GE_PLAYER_PRESENT);
static_assert(event_of<UpgradeIntent> == GE_PLAYER_UPGRADE);
static_assert(event_of<UpgradeView> == GE_PLAYER_UPGRADE);
static_assert(event_of<VehicleInput> == GE_PLAYER_VEHICLE);   // net255
static_assert(event_of<ItemEffect> == GE_PLAYER_ITEM_EFFECT); // net313
static_assert(is_view<ItemEffect> && !is_intent<ItemEffect>);
static_assert(event_of<ConditionChange> == GE_PLAYER_CONDITION); // net316
static_assert(is_view<ConditionChange> && !is_intent<ConditionChange>);
static_assert(event_of<TutorialIntent> == GE_PLAYER_TUTORIAL); // net319
static_assert(is_intent<TutorialIntent> && !is_view<TutorialIntent>);
static_assert(event_of<WorldWindIntent> == GE_PLAYER_WORLD_WIND); // net372
static_assert(is_intent<WorldWindIntent> && !is_view<WorldWindIntent>);
static_assert(event_of<WorldFireIntent> == GE_PLAYER_WORLD_FIRE); // net415
static_assert(is_intent<WorldFireIntent> && !is_view<WorldFireIntent>);
static_assert(find(u16(GE_MOVE_ACTOR)) == nullptr);
static_assert(is_intent<UseObject> && !is_view<UseObject>);
static_assert(is_view<DialogView> && !is_intent<DialogView>);
static_assert(is_intent<UpgradeIntent> && is_view<UpgradeView> && !is_view<UpgradeIntent>);

TEST_CASE("protocol registry: directions of GE_PLAYER_* are as the server trusts them")
{
    // От клиента сервер принимает только намерения.
    for (const u16 event : { u16(GE_PLAYER_USE_OBJECT), u16(GE_PLAYER_DIALOG_SELECT), u16(GE_PLAYER_DIALOG_CLOSE), u16(GE_PLAYER_TRADE), u16(GE_PLAYER_UPGRADE),
             u16(GE_PLAYER_VEHICLE), u16(GE_PLAYER_TUTORIAL), u16(GE_PLAYER_WORLD_WIND), u16(GE_PLAYER_WORLD_FIRE) })
    {
        const MsgInfo* msg = find(event);
        REQUIRE(msg != nullptr);
        CHECK(msg->to_server);
    }
    for (const u16 event : { u16(GE_PLAYER_DIALOG_VIEW), u16(GE_PLAYER_PDA_STATE), u16(GE_PLAYER_PRESENT), u16(GE_PLAYER_ITEM_EFFECT), u16(GE_PLAYER_CONDITION) })
    {
        const MsgInfo* msg = find(event);
        REQUIRE(msg != nullptr);
        CHECK_FALSE(msg->to_server);
        CHECK(msg->to_client);
    }
    CHECK(find(u16(GE_PLAYER_UPGRADE))->to_client);
    CHECK(xr_strcmp(find(u16(GE_PLAYER_TRADE))->name, "trade") == 0);
    CHECK(xr_strcmp(name_of<UseObject>, "use") == 0);
    for (u32 i = 0; i < player_msg_count; ++i)
        CHECK(find(registry[i].event) == &registry[i]);
}

// ------------------------------------------------------------------ round-trip

TEST_CASE("protocol: WorldFireIntent round-trip, bad op is not read") // net415
{
    check_round_trip<WorldFireIntent>(
        [](Rng& r)
        {
            WorldFireIntent m;
            m.op = FireOp(r.below(2));
            if (m.op == FireOp::ignite)
            {
                m.point = { float(r.below(2000)) - 1000.f, float(r.below(100)), float(r.below(2000)) - 1000.f };
                m.radius = float(r.below(9)) * 0.5f;
            }
            return m;
        });
    WorldFireIntent clear;
    clear.op = FireOp::clear;
    const auto P = encode(clear);
    P->B.data[P->B.count - 1] = 7; // операция - единственный байт
    WorldFireIntent out;
    CHECK_FALSE(read(*P, out));
}

TEST_CASE("protocol: WorldWindIntent round-trip") // net372
{
    check_round_trip<WorldWindIntent>(
        [](Rng& r)
        {
            return WorldWindIntent{ float(r.below(400)) / 10.f - 1.f, float(r.below(361)) - 1.f, float(r.below(101)) / 100.f };
        });
}

TEST_CASE("protocol: TutorialIntent round-trip") // net319
{
    check_round_trip<TutorialIntent>(
        [](Rng& r)
        {
            TutorialIntent t{ static_cast<TutorialOp>(r.below(2)), r.text(), r.below(100000) }; // net321: номер показа
            if (t.op == TutorialOp::call)
                t.function = r.text();
            return t;
        });
}

TEST_CASE("protocol: ConditionChange round-trip") // net316
{
    check_round_trip<ConditionChange>(
        [](Rng& r)
        {
            return ConditionChange{ static_cast<ConditionParam>(r.below(7)), r.real() };
        });
}

TEST_CASE("protocol: ConditionChange with unknown parameter is not read") // net316
{
    const auto P = fresh_packet();
    P->w_u8(7); // параметра 7 нет
    P->w_float(1.f);
    ConditionChange c{};
    CHECK_FALSE(read(*P, c));
}

TEST_CASE("protocol: ItemEffect round-trip") // net313
{
    check_round_trip<ItemEffect>(
        [](Rng& r)
        {
            return ItemEffect{ r.text(40) };
        });
}

TEST_CASE("protocol: VehicleInput round-trip") // net255
{
    check_round_trip<VehicleInput>(
        [](Rng& r)
        {
            return VehicleInput{ r.id(), static_cast<VehicleKey>(r.below(9)), r.coin() };
        });
}

TEST_CASE("protocol: VehicleInput with unknown key is not read") // net255
{
    const auto P = fresh_packet();
    P->w_u16(7);
    P->w_u8(9); // клавиши 9 нет
    P->w_u8(1);
    VehicleInput input{};
    CHECK_FALSE(read(*P, input));
}

TEST_CASE("protocol: UseObject round-trip")
{
    check_round_trip<UseObject>(random_use);
}

TEST_CASE("protocol: DialogSelect round-trip")
{
    check_round_trip<DialogSelect>(random_select);
}

TEST_CASE("protocol: DialogClose round-trip")
{
    check_round_trip<DialogClose>(
        [](Rng&)
        {
            return DialogClose{};
        },
        1);
}

TEST_CASE("protocol: DialogView round-trip")
{
    check_round_trip<DialogView>(random_view, 60);
}

TEST_CASE("protocol: TradeIntent round-trip")
{
    check_round_trip<TradeIntent>(random_trade);
}

TEST_CASE("protocol: UpgradeIntent round-trip")
{
    check_round_trip<UpgradeIntent>(random_upgrade_intent);
}

TEST_CASE("protocol: UpgradeView round-trip")
{
    check_round_trip<UpgradeView>(random_upgrade_view, 40);
}

TEST_CASE("protocol: PresentCmd round-trip")
{
    check_round_trip<PresentCmd>(random_present);
}

TEST_CASE("protocol: PdaChunk round-trip")
{
    check_round_trip<PdaChunk>(random_pda, 30);
}

// ------------------------------------------------------------------ формат байт

// Формат пакетов R1 не менял: те же поля в том же порядке, что писали
// ручные w_*/r_* (net158-net171).
TEST_CASE("protocol wire format: TradeIntent transfer")
{
    const TradeIntent t{ TradeOp::transfer, object_id(10), object_id(20), 0, 0, object_id(30), true, false };
    const auto P = encode(t);
    CHECK(P->B.count == 1 + 2 + 2 + 2 + 1 + 1);
    CHECK(P->r_u8() == 1);
    CHECK(P->r_u16() == 10);
    CHECK(P->r_u16() == 20);
    CHECK(P->r_u16() == 30);
    CHECK(P->r_u8() == 1);
    CHECK(P->r_u8() == 0);
}

TEST_CASE("protocol wire format: closed DialogView is one zero byte")
{
    const auto P = encode(DialogView{});
    REQUIRE(P->B.count == 1);
    CHECK(P->B.data[0] == 0);
}

TEST_CASE("protocol wire format: DialogView flags byte")
{
    DialogView v;
    v.open = true;
    v.partner = object_id(7);
    v.no_break = true;
    v.mechanic = true;
    const auto P = encode(v);
    CHECK(P->r_u8() == 1);
    CHECK(P->r_u16() == 7);
    CHECK(P->r_u8() == (1 | 4));
    CHECK(P->r_u8() == 0); // topic
    CHECK(P->r_u8() == 0); // answers
    CHECK(P->r_u8() == 0); // options
    CHECK(P->r_eof());
}

TEST_CASE("protocol wire format: UpgradeView starts with its tag, PdaChunk header")
{
    UpgradeView v;
    v.repair_question = "";
    CHECK(encode(v)->B.data[0] == UpgradeView::tag);

    PdaChunk c;
    c.section = PdaSection::player;
    c.chunk = 1;
    c.chunks = 3;
    c.size = 100;
    c.data = { 1, 2, 3 };
    const auto P = encode(c);
    CHECK(P->r_u8() == 4);
    CHECK(P->r_u16() == 1);
    CHECK(P->r_u16() == 3);
    CHECK(P->r_u32() == 100);
    CHECK(P->r_u16() == 3);
    CHECK(P->r_elapsed() == 3);
}

// ------------------------------------------------------------------ повреждённые пакеты

TEST_CASE("protocol: unknown operation is not read")
{
    const auto trade = fresh_packet();
    trade->w_u8(2); // нет такой TradeOp
    trade->w_u16(1);
    trade->w_u16(2);
    TradeIntent t;
    CHECK_FALSE(read(*trade, t));

    for (const u8 op : { u8(0), u8(19), u8(0xff) })
    {
        const auto present = fresh_packet();
        present->w_u8(op);
        PresentCmd c;
        CHECK_FALSE(read(*present, c));
    }

    const auto flags = fresh_packet();
    flags->w_u8(1);
    flags->w_u16(5);
    flags->w_u8(8); // неизвестный флаг окна
    flags->w_u8(0);
    flags->w_u8(0);
    flags->w_u8(0);
    DialogView v;
    CHECK_FALSE(read(*flags, v));
}

TEST_CASE("protocol: GE_PLAYER_UPGRADE intent and view are not confused")
{
    Rng r;
    const auto intent = encode(random_upgrade_intent(r));
    UpgradeView view;
    CHECK_FALSE(read(*intent, view));

    UpgradeView v = random_upgrade_view(r);
    const auto packet = encode(v);
    UpgradeIntent i;
    CHECK_FALSE(read(*packet, i));
}

TEST_CASE("protocol: string without terminator is not read past the packet")
{
    const auto P = fresh_packet();
    const char text[] = { 'a', 'b', 'c' };
    P->w(text, sizeof(text));
    DialogSelect s;
    CHECK_FALSE(read(*P, s));
}

TEST_CASE("protocol: list longer than its limit")
{
    DialogView v;
    v.open = true;
    v.answers.resize(DialogView::max_lines + 1, TalkLine{ false, "a", "b" });

    const auto P = fresh_packet();
    P->w_u16(0x1234); // что-то уже в пакете
    CHECK_FALSE(write(*P, v));
    CHECK(P->B.count == 2); // откат к началу сообщения
    CHECK(encoded_size(v) == 0);

    const auto crafted = fresh_packet();
    crafted->w_u8(1);
    crafted->w_u16(5);
    crafted->w_u8(0);
    crafted->w_u8(0);
    crafted->w_u8(u8(DialogView::max_lines + 1)); // счётчик больше предела
    DialogView read_back;
    CHECK_FALSE(read(*crafted, read_back));
}

TEST_CASE("protocol: PdaChunk header is validated")
{
    PdaChunk c;
    c.chunks = 2;
    c.chunk = 2; // номер вне раздела
    CHECK_FALSE(write(*fresh_packet(), c));

    c.chunk = 0;
    c.size = 2;
    c.data = { 1, 2, 3 }; // кусок больше раздела
    CHECK_FALSE(write(*fresh_packet(), c));

    c.size = 100000;
    c.data.assign(PdaChunk::max_chunk_bytes + 1, 0);
    CHECK_FALSE(write(*fresh_packet(), c));
}

TEST_CASE("protocol: writer does not overflow NET_Packet")
{
    const auto P = fresh_packet();
    xr_vector<u8> filler(NET_PacketSizeLimit - 4, 0);
    P->w(filler.data(), u32(filler.size()));
    const u32 before = P->B.count;
    CHECK_FALSE(write(*P, DialogSelect{ "abcdef" }));
    CHECK(P->B.count == before);
    CHECK(write(*P, UseObject{ object_id(1) })); // 2 байта ещё влезают
}

// ------------------------------------------------------------------ приём

TEST_CASE("protocol receive: payload goes to the handler of its side")
{
    u32 calls = 0;
    ObjectId used = ObjectId::none;
    auto on_server = [&](const auto& payload)
    {
        ++calls;
        if constexpr (std::is_same_v<std::decay_t<decltype(payload)>, UseObject>)
            used = payload.object;
    };

    const auto use = encode(UseObject{ object_id(42) });
    CHECK(receive<Side::server>(PlayerMsg::use_object, *use, on_server) == Received::handled);
    CHECK(calls == 1);
    CHECK(used == object_id(42));

    // Вид разговора на сервер не ходит: пропуск без разбора.
    const auto view = encode(DialogView{});
    CHECK(receive<Side::server>(PlayerMsg::dialog_view, *view, on_server) == Received::not_for_this_side);
    CHECK(calls == 1);

    const auto broken = prefix_of(*use, 1);
    CHECK(receive<Side::server>(PlayerMsg::use_object, *broken, on_server) == Received::malformed);
    CHECK(calls == 1);

    u32 client_calls = 0;
    auto on_client = [&](const auto&)
    {
        ++client_calls;
    };
    view->r_pos = 0;
    CHECK(receive<Side::client>(PlayerMsg::dialog_view, *view, on_client) == Received::handled);
    CHECK(client_calls == 1);
}

TEST_CASE("protocol: WorldFire round-trip, bad state and size are not read") // net412
{
    check_round_trip<WorldFire>(
        [](Rng& r)
        {
            WorldFire m;
            m.snapshot = u8(r.below(2));
            m.cell_size = 0.5f + float(r.below(4)) * 0.5f;
            const u32 n = r.below(40);
            for (u32 i = 0; i < n; ++i)
                m.cells
                    .push_back({ s32(r.below(2000)) - 1000, s32(r.below(2000)) - 1000, float(r.below(500)) * 0.1f, FireCellState(r.below(4)), u8(r.below(256)) });
            m.has_objects = u8(r.below(2)); // net416: горящие тела
            if (m.has_objects)
                for (u32 i = 0, k = r.below(10); i < k; ++i)
                    m.objects.push_back({ u16(r.below(65535)), u8(r.below(256)) });
            m.has_campfires = u8(r.below(2)); // net417: костры
            if (m.has_campfires)
                for (u32 i = 0, k = r.below(20); i < k; ++i)
                    m.campfires.push_back({ u16(r.below(65535)), u8(r.below(2)) });
            return m;
        });
    WorldFire bad;
    bad.cells.push_back({ 1, 2, 3.f, FireCellState::burning, 200 });
    const auto P = encode(bad);
    // состояние клетки - байт перед силой (за ней - has_objects, net416, и has_campfires, net417): 4 - недопустимо
    P->B.data[P->B.count - 4] = 4;
    WorldFire out;
    CHECK_FALSE(read(*P, out));
    // net416: has_objects - только 0 или 1
    WorldFire bad2;
    const auto P2 = encode(bad2);
    P2->B.data[P2->B.count - 2] = 2;
    WorldFire out2;
    CHECK_FALSE(read(*P2, out2));
    // net417: костёр - горит 0 или 1
    WorldFire bad3;
    bad3.has_campfires = 1;
    bad3.campfires.push_back({ 7, 1 });
    const auto P3 = encode(bad3);
    P3->B.data[P3->B.count - 1] = 2;
    WorldFire out3;
    CHECK_FALSE(read(*P3, out3));
}
