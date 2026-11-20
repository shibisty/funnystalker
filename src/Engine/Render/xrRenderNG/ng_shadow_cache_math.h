#pragma once
// net1435 (пакет 18): кэш статического слоя карт теней NG - учёт без зависимостей от рендера.
// Вынесено из ng_lights.cpp, чтобы проверяться тестами (src/Tests/xrTests/test_render_ng.cpp); ng_lights.cpp зовёт
// эти функции. Здесь: ключ группы ламп (хеш), слоты кэша с вытеснением давно не использованного, правило
// «группа стоит на месте с прошлого раза». Сами карты (копии слоя атласа) остаются в рендере.
// Зависит только от xrCore (Fvector, u32/u64); подключается после него.
#include <cstddef>

namespace xray::render::ng_shadow_cache
{
constexpr u64 fnv_seed = 1469598103934665603ull;

inline u64 fnv(u64 h, const void* p, size_t n)
{
    const u8* b = static_cast<const u8*>(p);
    for (size_t i = 0; i < n; ++i)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

// Число в целых долях (s долей на единицу), округление до ближайшего: дрожание меньше доли ключ не меняет.
inline int quantize(float v, float s)
{
    return int(v * s + (v >= 0.f ? 0.5f : -0.5f));
}

// Что у лампы определяет её карту теней: где стоит, куда светит, конус, дальность, размер и место в атласе, тип.
struct LampKey
{
    Fvector position, direction;
    float cone, range;
    int size, atlas_x, atlas_y, type;
};

// Добавляет лампу к хешу группы. identity - сама лампа (её адрес): та же геометрия у другой лампы - другой ключ.
inline u64 hash_lamp(u64 h, const void* identity, const LampKey& key)
{
    const int k[12] = { quantize(key.position.x, 1000.f), quantize(key.position.y, 1000.f), quantize(key.position.z, 1000.f), quantize(key.direction.x, 2000.f),
        quantize(key.direction.y, 2000.f), quantize(key.direction.z, 2000.f), quantize(key.cone, 10000.f), quantize(key.range, 1000.f), key.size, key.atlas_x,
        key.atlas_y, key.type };
    h = fnv(h, &identity, sizeof(identity));
    h = fnv(h, k, sizeof(k));
    return h;
}

// Слоты кэша: в каком слоте лежит слой группы с данным хешем и какой слот отдать под новый.
template <u32 slot_count>
struct SlotCache
{
    struct Entry
    {
        u64 hash{};
        u32 last_used{};
        bool valid{};
    };

    Entry entries[slot_count];

    // слот с этим хешем или -1
    int find(u64 hash) const
    {
        for (u32 i = 0; i < slot_count; ++i)
            if (entries[i].valid && entries[i].hash == hash)
                return int(i);
        return -1;
    }

    // слот использован в этом кадре
    void touch(int slot, u32 frame)
    {
        entries[slot].last_used = frame;
    }

    // слот под новую запись: первый свободный, иначе - тот, которым дольше всех не пользовались
    u32 victim() const
    {
        u32 slot = 0;
        for (u32 i = 0; i < slot_count; ++i)
        {
            if (!entries[i].valid)
            {
                slot = i;
                break;
            }
            if (entries[i].last_used < entries[slot].last_used)
                slot = i;
        }
        return slot;
    }

    void put(u32 slot, u64 hash, u32 frame)
    {
        entries[slot] = { hash, frame, true };
    }

    void clear()
    {
        for (Entry& entry : entries)
            entry.valid = false;
    }
};

// Стоит ли группа id на месте: тот же хеш, что в прошлый раз. Запоминает нынешний хеш.
template <typename Map>
inline bool still_since_last(Map& previous, u32 id, u64 hash)
{
    const auto it = previous.find(id);
    const bool still = it != previous.end() && it->second == hash;
    previous[id] = hash;
    return still;
}
} // namespace xray::render::ng_shadow_cache
