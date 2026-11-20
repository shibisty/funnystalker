#pragma once
// net1435 (пакет 14): формат профиля игрока - то, что не требует ни актёра, ни уровня.
// Имена файлов, чтение места игрока, состояния персонажа и описаний предметов из ltx. Вынесено из
// player_profile.cpp, чтобы проверяться тестами (src/Tests/xrTests/test_game_player.cpp) без xrGame.dll.
// Зависит только от xrCore (CInifile, строки); подключается после него.
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace player_profile
{
namespace format
{
constexpr pcstr player_section = "player";
constexpr pcstr place_section = "place";

inline int read_int(const CInifile& ini, pcstr section, pcstr key, int def)
{
    return ini.line_exist(section, key) ? atoi(ini.r_string(section, key)) : def;
}

// Имя игрока -> часть имени файла: латиница, цифры, '_', '-', '.' и байты не-ASCII (имена в UTF-8) остаются,
// всё прочее (разделители пути, пробелы, знаки) заменяется на '_'. Пустое имя - "player".
inline void safe_name(string128& out, pcstr player_name)
{
    u32 n = 0;
    for (pcstr c = player_name; c && *c && n + 1 < sizeof(out); ++c)
    {
        const char ch = *c;
        const bool plain =
            (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.' || u8(ch) >= 0x80;
        out[n++] = plain ? ch : '_';
    }
    out[n] = 0;
    if (!n)
        xr_strcpy(out, "player");
}

// Профиль рядом с сейвом мира: имя файла сейва (с расширением) -> "<сейв>.player.ltx". Путь от $game_saves$.
inline void save_profile_name(string_path& out, pcstr save_file)
{
    xr_strcpy(out, save_file);
    if (char* dot = strrchr(out, '.'))
        *dot = 0;
    xr_strcat(out, ".player.ltx");
}

// Профиль игрока по его имени: "players\<имя>.player.ltx". Путь от $game_saves$.
inline void player_profile_name(string_path& out, pcstr player_name)
{
    string128 safe;
    safe_name(safe, player_name);
    strconcat(sizeof(out), out, "players\\", safe, ".player.ltx");
}

// Секция описания предмета номер index.
inline void item_section(string32& out, u32 index)
{
    xr_sprintf(out, "item_%03u", index);
}

// Куда положить предмет: место (слот/пояс/рюкзак), номер слота, остаток доз (-1 - не записан).
struct placement
{
    u16 place{};
    u16 slot{};
    int uses{ -1 };
};

inline placement read_placement(const CInifile& ini, pcstr section, u16 default_place, u16 no_slot)
{
    placement result;
    result.place = u16(read_int(ini, section, "place", default_place));
    result.slot = u16(read_int(ini, section, "slot", no_slot));
    result.uses = read_int(ini, section, "uses", -1);
    return result;
}

// Апгрейды предмета: список через запятую. Прежнее содержимое out заменяется.
template <typename Container>
inline void read_upgrades(const CInifile& ini, pcstr section, Container& out)
{
    out.clear();
    if (!ini.line_exist(section, "upgrades"))
        return;
    const pcstr list = ini.r_string(section, "upgrades");
    const int count = _GetItemCount(list);
    for (int i = 0; i < count; ++i)
    {
        string128 upgrade;
        out.push_back(_GetItem(list, i, upgrade));
    }
}

// Состояние персонажа. Отрицательное значение - в профиле не записано, у тела не менять.
struct vitals
{
    u32 money{ 0 };
    float health{ -1.f }, power{ -1.f }, radiation{ -1.f }, psy_health{ -1.f }, satiety{ -1.f };
    u16 active_slot{};
    u32 item_count{ 0 };
};

inline vitals read_vitals(const CInifile& ini, u16 no_slot)
{
    vitals result;
    result.money = ini.read_if_exists<u32>(player_section, "money", 0);
    result.health = ini.read_if_exists<float>(player_section, "health", -1.f);
    result.power = ini.read_if_exists<float>(player_section, "power", -1.f);
    result.radiation = ini.read_if_exists<float>(player_section, "radiation", -1.f);
    result.psy_health = ini.read_if_exists<float>(player_section, "psy_health", -1.f);
    result.satiety = ini.read_if_exists<float>(player_section, "satiety", -1.f);
    result.active_slot = u16(read_int(ini, player_section, "active_slot", no_slot));
    result.item_count = ini.read_if_exists<u32>(player_section, "item_count", 0);
    return result;
}

// Место игрока: true - в профиле записано место на уровне level_name (без учёта регистра) и координата
// разобрана; иначе position не меняется.
inline bool read_place(const CInifile& ini, pcstr level_name, Fvector& position)
{
    if (!level_name || !ini.line_exist(place_section, "level") || !ini.line_exist(place_section, "position"))
        return false;
    if (0 != xr_stricmp(ini.r_string(place_section, "level"), level_name))
        return false;
    float x, y, z;
    if (3 != sscanf(ini.r_string(place_section, "position"), "%f,%f,%f", &x, &y, &z))
        return false;
    position.set(x, y, z);
    return true;
}
} // namespace format
} // namespace player_profile
