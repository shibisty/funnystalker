#pragma once
// net186 (R1): GE_PLAYER_PDA_STATE (net163) - кусок раздела ПДА. Сервер ->
// владелец актёра. Раздел собирается из кусков по порядку.
//
// net193 (R5): содержимое разделов - здесь же, сообщениями кодека (encode /
// decode в байты раздела). Сервер собирает разделы из мира
// (mp/server/pda.h), клиент применяет их к своему ПДА (mp/client/pda.h);
// формат - только тут, и его проверяют тесты (xrTests/test_pda.cpp).
//
// Состояние мира, которое пишется своим save() (CMapLocation, CGameTask,
// GAME_NEWS_DATA), едет непрозрачными байтами с длиной: кодек не знает этих
// классов, а длина даёт разбору раздела не зависеть от них.
#include "../core/ids.h"
#include "codec.h"

namespace mp::protocol
{
enum class PdaSection : u8
{
    map = 0,    // net163: состав меток: id, тип, состояние, уровень (+ позиции)
    tasks = 1,  // net164: задания по одному
    news = 2,   // новости добавкой
    pos = 3,    // net164: только позиции меток, квантованные до 2 м
    player = 4, // net166: деньги актёра и собеседника
    trade = 5,  // net167: цены предметов у собеседника, пока идёт разговор
    stats = 6,  // net169: вкладка статистики ПДА (значения Lua сервера)
};

inline constexpr u8 pda_section_count = 7;

[[nodiscard]] constexpr bool wire_valid(PdaSection s) noexcept
{
    return static_cast<u8>(s) < pda_section_count;
}

[[nodiscard]] constexpr u8 index_of(PdaSection s) noexcept
{
    return static_cast<u8>(s);
}

[[nodiscard]] constexpr pcstr section_name(PdaSection s) noexcept
{
    switch (s)
    {
    case PdaSection::map:    return "map";
    case PdaSection::tasks:  return "tasks";
    case PdaSection::news:   return "news";
    case PdaSection::pos:    return "pos";
    case PdaSection::player: return "player";
    case PdaSection::trade:  return "trade";
    case PdaSection::stats:  return "stats";
    }
    return "?";
}

// ------------------------------------------------------------------ куски

struct PdaChunk
{
    static constexpr u32 max_chunk_bytes = 12 * 1024;

    PdaSection section{ PdaSection::map };
    u16 chunk{ 0 };     // номер куска
    u16 chunks{ 1 };    // кусков в разделе
    u32 size{ 0 };      // размер раздела целиком
    xr_vector<u8> data; // байты этого куска

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(section, chunk, chunks, size, bytes<u16>(data, max_chunk_bytes));
        if (chunks == 0 || chunk >= chunks || data.size() > size)
            ar.fail();
    }

    bool operator==(const PdaChunk&) const = default;
};

// Сколько кусков у раздела size байт (пустой раздел - один пустой кусок).
[[nodiscard]] constexpr u32 pda_chunks_for(u32 size) noexcept
{
    return size ? (size - 1) / PdaChunk::max_chunk_bytes + 1 : 1;
}

// Раздел -> куски по max_chunk_bytes (пустой раздел - один пустой кусок).
// Пустой результат - раздел не делится на u16 кусков (не отправлять).
[[nodiscard]] inline xr_vector<PdaChunk> split_section(PdaSection section, const xr_vector<u8>& data)
{
    const u32 size = u32(data.size());
    const u32 chunks = pda_chunks_for(size);
    xr_vector<PdaChunk> out;
    if (data.size() != size || chunks > 0xffffu)
        return out;
    out.resize(chunks);
    for (u32 i = 0; i < chunks; ++i)
    {
        PdaChunk& c = out[i];
        const u32 offset = i * PdaChunk::max_chunk_bytes;
        const u32 len = std::min<u32>(PdaChunk::max_chunk_bytes, size - offset);
        c.section = section;
        c.chunk = u16(i);
        c.chunks = u16(chunks);
        c.size = size;
        c.data.assign(data.begin() + offset, data.begin() + offset + len);
    }
    return out;
}

// Сборка одного раздела из кусков. Куски идут по порядку (канал надёжный и
// упорядоченный); кусок 0 начинает раздел заново. Всё, что не сходится
// (номер не по порядку, другой размер или число кусков, кусок не той длины),
// сбрасывает сборку - раздел придёт снова, когда изменится.
class PdaAssembly
{
public:
    enum class Push : u8
    {
        partial,  // ждём следующий кусок
        complete, // раздел собран - data()
        dropped,  // кусок не к месту, сборка сброшена
    };

    Push push(const PdaChunk& c)
    {
        if (c.chunk == 0)
        {
            m_data.clear();
            m_size = c.size;
            m_chunks = pda_chunks_for(c.size) == c.chunks ? c.chunks : u16(0);
            m_received = 0;
        }
        const bool last = u32(c.chunk) + 1 == c.chunks;
        const size_t expected = last ? size_t(m_size) - m_data.size() : PdaChunk::max_chunk_bytes;
        if (m_chunks == 0 || c.chunks != m_chunks || c.size != m_size || c.chunk != m_received || m_data.size() > m_size || c.data.size() != expected)
        {
            m_chunks = 0;
            m_received = 0;
            m_data.clear();
            return Push::dropped;
        }
        m_data.insert(m_data.end(), c.data.begin(), c.data.end());
        if (++m_received < m_chunks)
            return Push::partial;
        m_chunks = 0; // следующий раздел - с куска 0
        return Push::complete;
    }

    [[nodiscard]] const xr_vector<u8>& data() const noexcept
    {
        return m_data;
    }

private:
    xr_vector<u8> m_data;
    u32 m_size{ 0 };
    u16 m_chunks{ 0 };
    u16 m_received{ 0 };
};

// ------------------------------------------------------------------ разделы

// Деньги актёра (сделки, награды скриптов - на сервере) и собеседника (для
// окна торговли).
struct PdaPlayer
{
    static constexpr PdaSection section = PdaSection::player;

    u32 money{ 0 };
    ObjectId partner{ ObjectId::none };
    u32 partner_money{ 0 };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(money, partner, partner_money);
    }

    bool operator==(const PdaPlayer&) const = default;
};

// Цена предмета у собеседника, как её видит окно торговли (CTrade у
// собеседника, pThis = собеседник): buying - собеседник покупает (предмет
// актёра), иначе продаёт (свой).
struct PdaPrice
{
    ObjectId item{ ObjectId::none };
    bool buying{ false };
    u32 price{ 0 };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(item, buying, price);
    }

    bool operator==(const PdaPrice&) const = default;
};

struct PdaTrade
{
    static constexpr PdaSection section = PdaSection::trade;
    static constexpr u32 max_prices = 0xffff;

    ObjectId partner{ ObjectId::none }; // none - не торгует
    xr_vector<PdaPrice> prices;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(partner, list<u32>(prices, max_prices));
        if (!valid(partner) && !prices.empty())
            ar.fail();
    }

    bool operator==(const PdaTrade&) const = default;
};

struct PdaAchievement
{
    shared_str functor; // [achievements] <секция> functor
    bool value{ false };

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(functor, value);
    }

    bool operator==(const PdaAchievement&) const = default;
};

// Вкладка статистики: pda.get_stat(i), pda.get_monster_back/icon,
// pda.get_favorite_weapon и функторы достижений - посчитаны Lua сервера.
struct PdaStats
{
    static constexpr PdaSection section = PdaSection::stats;
    static constexpr u32 max_stats = 32;
    static constexpr u32 max_achievements = 1024;

    xr_vector<shared_str> stats;
    shared_str monster_back;
    shared_str monster_icon;
    shared_str favorite_weapon;
    xr_vector<PdaAchievement> achievements;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(list<u8>(stats, max_stats), monster_back, monster_icon, favorite_weapon, list<u16>(achievements, max_achievements));
    }

    bool operator==(const PdaStats&) const = default;
};

[[nodiscard]] inline bool same_position(const Fvector& a, const Fvector& b) noexcept
{
    return std::memcmp(&a, &b, sizeof(Fvector)) == 0; // побайтно, как в пакете
}

// Метка карты: ключ (объект, тип), состояние (CMapLocation::save - подсказка,
// флаги, задание-владелец), уровень и позиция (квантованная до 2 м).
struct PdaSpot
{
    static constexpr u32 max_state_bytes = 0xffff;

    ObjectId id{ ObjectId::none };
    shared_str spot;
    xr_vector<u8> state;
    shared_str level;
    Fvector pos{};

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(id, spot, bytes<u16>(state, max_state_bytes), level, pos);
    }

    bool operator==(const PdaSpot& o) const
    {
        return id == o.id && spot == o.spot && state == o.state && level == o.level && same_position(pos, o.pos);
    }
};

inline constexpr u32 pda_max_spots = 1u << 16;

struct PdaMap
{
    static constexpr PdaSection section = PdaSection::map;

    xr_vector<PdaSpot> spots;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(list<u32>(spots, pda_max_spots));
    }

    bool operator==(const PdaMap&) const = default;
};

// Только позиции меток: живые НПС двигаются, состав меток - нет.
struct PdaPosition
{
    ObjectId id{ ObjectId::none };
    shared_str spot;
    Fvector pos{};
    shared_str level;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(id, spot, pos, level);
    }

    bool operator==(const PdaPosition& o) const
    {
        return id == o.id && spot == o.spot && level == o.level && same_position(pos, o.pos);
    }
};

struct PdaPositions
{
    static constexpr PdaSection section = PdaSection::pos;

    xr_vector<PdaPosition> spots;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(list<u32>(spots, pda_max_spots));
    }

    bool operator==(const PdaPositions&) const = default;
};

// Задание - байтами CGameTask::save (id задания - первым полем).
struct PdaTask
{
    static constexpr u32 max_state_bytes = 1u << 20;

    xr_vector<u8> state;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(bytes<u32>(state, max_state_bytes));
    }

    bool operator==(const PdaTask&) const = default;
};

struct PdaTasks
{
    static constexpr PdaSection section = PdaSection::tasks;
    static constexpr u32 max_tasks = 1u << 16;
    static constexpr u32 max_active = 8; // g_active_task_id[eTaskTypeCount]

    xr_vector<PdaTask> tasks;
    xr_vector<shared_str> active; // g_active_task_id по типам заданий

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(list<u32>(tasks, max_tasks), list<u8>(active, max_active));
    }

    bool operator==(const PdaTasks&) const = default;
};

// Новость - байтами GAME_NEWS_DATA::save.
struct PdaNewsItem
{
    static constexpr u32 max_state_bytes = 1u << 16;

    xr_vector<u8> state;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(bytes<u32>(state, max_state_bytes));
    }

    bool operator==(const PdaNewsItem&) const = default;
};

// Новости добавкой: в реестре сервера total новостей, items - новости с
// номера first (не больше max_items за раз; реестр очищен - first = 0).
struct PdaNews
{
    static constexpr PdaSection section = PdaSection::news;
    static constexpr u32 max_items = 32;

    u32 total{ 0 };
    u32 first{ 0 };
    xr_vector<PdaNewsItem> items;

    template <class Ar>
    void serialize(Ar& ar)
    {
        ar(total, first, list<u8>(items, max_items));
        if (first > total || items.size() > total - first)
            ar.fail();
    }

    bool operator==(const PdaNews&) const = default;
};

template <class M>
concept PdaSectionMessage = Serializable<M> && requires
{
    { M::section }->std::convertible_to<PdaSection>;
};
} // namespace mp::protocol
