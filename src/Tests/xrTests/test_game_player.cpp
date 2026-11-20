// net1435 (пакет 14): xrGame вне mp/ - игрок входит в мир: профиль, точка появления, погода под SDK.
//
// xrGame.dll в тесты не подключается: проверяется то, что из неё вынесено в заголовки без зависимостей от актёра и
// уровня - формат профиля игрока (actor/player_profile_format.h), выбор источника точки появления
// (game/player_spawn_place.h), правило «может ли скрипт менять погоду» (level/script_weather_rule.h).
// Сам движок зовёт эти же функции.
#include "tests.h"

// clang-format off
#include "Game/xrGame/actor/player_profile_format.h"
#include "Game/xrGame/game/player_spawn_place.h"
#include "Game/xrGame/level/script_weather_rule.h"
// clang-format on

#include <string>
#include <vector>

namespace game_player_test
{
namespace format = player_profile::format;

// Текст ltx -> CInifile только для чтения. Строки разделяются \r\n, как в файлах игры.
struct profile_text
{
    std::string text;
    IReader reader;
    CInifile ini;

    explicit profile_text(const char* source) : text(source), reader(text.data(), text.size()), ini(&reader) {}
};

std::string safe(pcstr name)
{
    string128 out;
    format::safe_name(out, name);
    return out;
}

std::string save_profile(pcstr save_file)
{
    string_path out;
    format::save_profile_name(out, save_file);
    return out;
}

std::string player_profile_file(pcstr name)
{
    string_path out;
    format::player_profile_name(out, name);
    return out;
}

Fvector vec(float x, float y, float z)
{
    Fvector v;
    v.set(x, y, z);
    return v;
}

// Профиль так, как его пишет player_profile::write (сокращённо).
constexpr pcstr sample_profile = "[player]\r\n"
                                 "version = 1\r\n"
                                 "name = Stalker\r\n"
                                 "money = 12500\r\n"
                                 "health = 0.7350\r\n"
                                 "power = 1.0000\r\n"
                                 "radiation = 0.0000\r\n"
                                 "psy_health = 0.9000\r\n"
                                 "satiety = 0.4500\r\n"
                                 "active_slot = 2\r\n"
                                 "item_count = 3\r\n"
                                 "[place]\r\n"
                                 "level = zaton\r\n"
                                 "position = -12.500,3.250,100.000\r\n"
                                 "direction = 0.0000,0.0000,1.0000\r\n"
                                 "[item_000]\r\n"
                                 "section = wpn_ak74\r\n"
                                 "place = 1\r\n"
                                 "slot = 3\r\n"
                                 "condition = 0.8100\r\n"
                                 "upgrades = up_gr_firstab_ak74, up_firsta_ak74,up_firstc_ak74\r\n"
                                 "ammo_elapsed = 17\r\n"
                                 "[item_001]\r\n"
                                 "section = medkit\r\n"
                                 "place = 3\r\n"
                                 "slot = 0\r\n"
                                 "uses = 2\r\n"
                                 "[item_002]\r\n"
                                 "section = bread\r\n";

TEST_SUITE("game_profile")
{
    TEST_CASE("player name becomes a file name: path separators and signs are replaced")
    {
        CHECK(safe("Stalker_01") == "Stalker_01");
        CHECK(safe("a-b.c") == "a-b.c");
        CHECK(safe("bad/na:me*?") == "bad_na_me__");
        CHECK(safe("..\\..\\system") == ".._.._system"); // из папки профилей именем не выйти
        CHECK(safe("two words") == "two_words");
        CHECK(safe("\"quoted\"<>|") == "_quoted____");
        CHECK(safe("") == "player");
        CHECK(safe(nullptr) == "player");

        // имена не на латинице (UTF-8) остаются как есть
        const char* cyrillic = "\xD0\x92\xD0\xB0\xD1\x81\xD1\x8F"; // «Вася»
        CHECK(safe(cyrillic) == cyrillic);

        // длинное имя обрезается под буфер, без выхода за него
        const std::string longest(300, 'x');
        CHECK(safe(longest.c_str()) == std::string(127, 'x'));

        // разные имена могут дать одно имя файла - это свойство замены, не ошибка разбора
        CHECK(safe("a/b") == safe("a_b"));
    }

    TEST_CASE("profile file names: next to the world save and by the player name")
    {
        CHECK(save_profile("quicksave.scop") == "quicksave.player.ltx");
        CHECK(save_profile("user - autosave.scop") == "user - autosave.player.ltx");
        CHECK(save_profile("day.2.scop") == "day.2.player.ltx"); // отрезается только последнее расширение
        CHECK(save_profile("noext") == "noext.player.ltx");

        CHECK(player_profile_file("Stalker") == "players\\Stalker.player.ltx");
        CHECK(player_profile_file("bad/name") == "players\\bad_name.player.ltx");
        CHECK(player_profile_file("") == "players\\player.player.ltx");
        CHECK(player_profile_file(std::string(300, 'x').c_str()) == "players\\" + std::string(127, 'x') + ".player.ltx");

        string32 section;
        format::item_section(section, 0);
        CHECK(std::string(section) == "item_000");
        format::item_section(section, 42);
        CHECK(std::string(section) == "item_042");
        format::item_section(section, 1234);
        CHECK(std::string(section) == "item_1234");
    }

    TEST_CASE("place of the player: only on the level where the player was saved")
    {
        profile_text file(sample_profile);

        Fvector position = vec(1, 2, 3);
        REQUIRE(format::read_place(file.ini, "zaton", position));
        CHECK(position.similar(vec(-12.5f, 3.25f, 100.f)));

        position = vec(1, 2, 3);
        CHECK(format::read_place(file.ini, "ZATON", position)); // имя уровня - без учёта регистра
        CHECK(position.similar(vec(-12.5f, 3.25f, 100.f)));

        // другой уровень: места нет, координата не тронута
        position = vec(1, 2, 3);
        CHECK_FALSE(format::read_place(file.ini, "jupiter", position));
        CHECK(position.similar(vec(1, 2, 3)));
        CHECK_FALSE(format::read_place(file.ini, "zaton_2", position));
        CHECK_FALSE(format::read_place(file.ini, "", position));
        CHECK_FALSE(format::read_place(file.ini, nullptr, position));
        CHECK(position.similar(vec(1, 2, 3)));
    }

    TEST_CASE("place of the player: a profile without a place or with a broken one")
    {
        Fvector position = vec(1, 2, 3);

        // профиль старого формата (до net1430) - секции места нет
        profile_text old_format("[player]\r\nmoney = 5\r\n");
        CHECK_FALSE(format::read_place(old_format.ini, "zaton", position));

        profile_text no_position("[place]\r\nlevel = zaton\r\n");
        CHECK_FALSE(format::read_place(no_position.ini, "zaton", position));

        profile_text no_level("[place]\r\nposition = 1.0,2.0,3.0\r\n");
        CHECK_FALSE(format::read_place(no_level.ini, "zaton", position));

        profile_text two_numbers("[place]\r\nlevel = zaton\r\nposition = 10.0,20.0\r\n");
        CHECK_FALSE(format::read_place(two_numbers.ini, "zaton", position));

        profile_text words("[place]\r\nlevel = zaton\r\nposition = here\r\n");
        CHECK_FALSE(format::read_place(words.ini, "zaton", position));
        CHECK(position.similar(vec(1, 2, 3))); // ни один неудачный разбор координату не испортил

        // пробелы после запятых и целые числа - читаются
        profile_text spaced("[place]\r\nlevel = pripyat\r\nposition = 7, -8.5, 9\r\n");
        REQUIRE(format::read_place(spaced.ini, "pripyat", position));
        CHECK(position.similar(vec(7.f, -8.5f, 9.f)));
    }

    TEST_CASE("state of the character: what is not written stays 'do not touch'")
    {
        constexpr u16 no_slot = 0xFFFF;

        profile_text file(sample_profile);
        const format::vitals full = format::read_vitals(file.ini, no_slot);
        CHECK(full.money == 12500);
        CHECK(full.health == doctest::Approx(0.735f));
        CHECK(full.power == doctest::Approx(1.f));
        CHECK(full.radiation == doctest::Approx(0.f));
        CHECK(full.psy_health == doctest::Approx(0.9f));
        CHECK(full.satiety == doctest::Approx(0.45f));
        CHECK(full.active_slot == 2);
        CHECK(full.item_count == 3);

        profile_text sparse("[player]\r\nmoney = 40\r\nhealth = 0.5\r\n");
        const format::vitals part = format::read_vitals(sparse.ini, no_slot);
        CHECK(part.money == 40);
        CHECK(part.health == doctest::Approx(0.5f));
        CHECK(part.power < 0.f);
        CHECK(part.radiation < 0.f);
        CHECK(part.psy_health < 0.f);
        CHECK(part.satiety < 0.f);
        CHECK(part.active_slot == no_slot);
        CHECK(part.item_count == 0);

        profile_text empty("[other]\r\nkey = value\r\n");
        const format::vitals none = format::read_vitals(empty.ini, no_slot);
        CHECK(none.money == 0);
        CHECK(none.health < 0.f);
        CHECK(none.active_slot == no_slot);
    }

    TEST_CASE("items: where an item goes, how many doses are left, its upgrades")
    {
        constexpr u16 ruck = 3, no_slot = 0xFFFF;
        profile_text file(sample_profile);

        const format::placement rifle = format::read_placement(file.ini, "item_000", ruck, no_slot);
        CHECK(rifle.place == 1);
        CHECK(rifle.slot == 3);
        CHECK(rifle.uses == -1); // не расходуемый предмет - доз нет

        const format::placement medkit = format::read_placement(file.ini, "item_001", ruck, no_slot);
        CHECK(medkit.place == 3);
        CHECK(medkit.slot == 0);
        CHECK(medkit.uses == 2);

        // описание без места: рюкзак, слота нет
        const format::placement bread = format::read_placement(file.ini, "item_002", ruck, no_slot);
        CHECK(bread.place == ruck);
        CHECK(bread.slot == no_slot);
        CHECK(bread.uses == -1);

        CHECK(format::read_int(file.ini, "item_000", "ammo_elapsed", 0) == 17);
        CHECK(format::read_int(file.ini, "item_000", "ammo_type", 5) == 5);
        CHECK(format::read_int(file.ini, "item_777", "ammo_type", 9) == 9); // нет секции - значение по умолчанию

        // апгрейды - список через запятую, пробелы вокруг имён отбрасываются; прежнее содержимое заменяется
        std::vector<std::string> upgrades = { "stale" };
        format::read_upgrades(file.ini, "item_000", upgrades);
        REQUIRE(upgrades.size() == 3);
        CHECK(upgrades[0] == "up_gr_firstab_ak74");
        CHECK(upgrades[1] == "up_firsta_ak74");
        CHECK(upgrades[2] == "up_firstc_ak74");

        format::read_upgrades(file.ini, "item_001", upgrades); // у предмета нет апгрейдов - список пуст
        CHECK(upgrades.empty());
    }
}

TEST_SUITE("game_spawn_place")
{
    using player_spawn::choose;
    using player_spawn::place;

    TEST_CASE("the body of a player: where the server puts it")
    {
        // вход в игру: стартовая точка игры главнее всего
        CHECK(choose(true, true, true, true) == place::start_position);
        CHECK(choose(true, false, true, false) == place::start_position);
        // стартовая точка ещё не известна - рядом с хостом
        CHECK(choose(true, true, false, true) == place::next_to_host);
        // возрождение: к хосту, а не на другой конец уровня
        CHECK(choose(false, true, true, true) == place::next_to_host);
        CHECK(choose(false, true, false, false) == place::next_to_host);
        // возрождение без хоста (сам хост) - на стартовую точку
        CHECK(choose(false, false, true, true) == place::start_position);
        // уровень без симуляции: ни стартовой точки, ни хоста - точка возрождения уровня
        CHECK(choose(true, false, false, true) == place::respawn_point);
        CHECK(choose(false, false, false, true) == place::respawn_point);
        // нет и её - начало координат
        CHECK(choose(true, false, false, false) == place::level_origin);
        CHECK(choose(false, false, false, false) == place::level_origin);
    }

    TEST_CASE("the choice never names a source that does not exist")
    {
        for (int bits = 0; bits < 16; ++bits)
        {
            const bool at_start = bits & 1, host = bits & 2, start = bits & 4, points = bits & 8;
            CAPTURE(bits);
            const place chosen = choose(at_start, host, start, points);
            if (chosen == place::next_to_host)
                CHECK(host);
            if (chosen == place::start_position)
                CHECK(start);
            if (chosen == place::respawn_point)
                CHECK(points);
            if (chosen == place::level_origin)
                CHECK((!host && !start && !points)); // начало координат - только когда больше некуда
        }
    }

    TEST_CASE("every source has its own line for the log")
    {
        const std::string host = player_spawn::describe(place::next_to_host);
        const std::string start = player_spawn::describe(place::start_position);
        const std::string point = player_spawn::describe(place::respawn_point);
        const std::string origin = player_spawn::describe(place::level_origin);
        CHECK(host == " (next to host)");
        CHECK(start == " (start position)");
        CHECK(point == " (level respawn point)");
        CHECK(origin.find("level origin") != std::string::npos);
    }
}

TEST_SUITE("game_weather_rule")
{
    TEST_CASE("scripts drive the weather in the game and under the SDK until the operator picks it by hand")
    {
        using script_weather::allowed;

        // игра (редактор закрыт): скрипты ведут погоду всегда
        CHECK(allowed(false, false, false));
        CHECK(allowed(false, false, true));
        CHECK(allowed(false, true, false));
        CHECK(allowed(false, true, true));
        // встроенный редактор без SDK: погода его
        CHECK_FALSE(allowed(true, false, false));
        CHECK_FALSE(allowed(true, false, true));
        // SDK: скрипты ведут погоду, пока оператор не выбрал её сам
        CHECK(allowed(true, true, false));
        CHECK_FALSE(allowed(true, true, true));
    }
}
} // namespace game_player_test
