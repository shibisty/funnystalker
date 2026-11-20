// net1435 (пакет 16): xrGame вне mp/ - таблицы из ltx и сравнение положений.
//
// Загрузчики таблиц (utils/ini_id_loader.h, utils/ini_table_loader.h): на них стоят группировки, ранги и репутации
// персонажей и таблицы отношений между ними - «список имён в одной строке» и «таблица чисел, строки по именам».
// Читают из глобального pSettings; тест на время кейса подставляет ltx из памяти.
// Сравнение положений (utils/matrix_utils.h): «насколько сдвинулся и повернулся объект» - им пользуются анимация
// и инверсная кинематика. xrGame.dll не подключается: всё в заголовках.
#include "tests.h"

// clang-format off
#include "Game/xrGame/utils/ini_id_loader.h"
#include "Game/xrGame/utils/ini_table_loader.h"
#include "Core/xrCore/vector.h" // Fquaternion: xrCore.h его только объявляет
#include "Game/xrGame/utils/matrix_utils.h"
// clang-format on

#include <string>

namespace game_tables_test
{
// Запись списка «имя, число» - как COMMUNITY_DATA у группировок (имя и номер команды).
struct faction_data
{
    shared_str id;
    int index;
    int team;

    faction_data(int index, shared_str id, pcstr team_text) : id(id), index(index), team(atoi(team_text)) {}
};

struct factions : CIni_IdToIndex<true, faction_data, shared_str, int, factions>
{
    static void InitIdToIndex()
    {
        section_name = "game_relations";
        line_name = "communities";
    }
};

// Запись списка одних имён - как у типов местности и прочих перечней без числа.
struct zone_data
{
    shared_str id;
    int index;

    zone_data(int index, shared_str id) : id(id), index(index) {}
};

struct zones : CIni_IdToIndex<false, zone_data, shared_str, int, zones>
{
    static void InitIdToIndex()
    {
        section_name = "game_relations";
        line_name = "zones";
    }
};

// Строки таблиц идут не в том порядке, что имена в списке: строка находит своё место по имени.
constexpr pcstr relations_text = "[game_relations]\r\n"
                                 "communities = actor, 0, stalker, 5,bandit,5 , monster, 9\r\n"
                                 "zones = swamp, forest, town\r\n"
                                 "[communities_relations]\r\n"
                                 "monster = -5000, -5000, -5000, 0\r\n"
                                 "bandit  = -5000, -1500, 1000, -5000\r\n"
                                 "actor   = 0, 500, -5000, -5000\r\n"
                                 "stalker = 500, 1000, -1500, -5000\r\n"
                                 "[communities_sympathy]\r\n"
                                 "actor = 0.0\r\n"
                                 "stalker = 0.25\r\n"
                                 "bandit = 0.5\r\n"
                                 "monster = 1.0\r\n"
                                 "[communities_short]\r\n"
                                 "actor = 1, 2\r\n"
                                 "stalker = 3\r\n"
                                 "bandit = 4, 5, 6, 7\r\n"
                                 "monster = 8, 9, 10\r\n";

// pSettings на время кейса - ltx из памяти; списки имён загружены и после кейса удалены.
struct relations_fixture
{
    std::string text;
    IReader reader;
    CInifile ini;
    const CInifile* previous;

    relations_fixture() : text(relations_text), reader(text.data(), text.size()), ini(&reader), previous(pSettings)
    {
        pSettings = &ini;
        factions::InitInternal();
        zones::InitInternal();
    }

    ~relations_fixture()
    {
        factions::DeleteIdToIndexData();
        zones::DeleteIdToIndexData();
        pSettings = previous;
    }
};

Fmatrix turned_y(float angle, float x, float y, float z)
{
    Fmatrix result;
    result.rotateY(angle);
    result.c.set(x, y, z);
    return result;
}

TEST_SUITE("game_ini_tables")
{
    TEST_CASE_FIXTURE(relations_fixture, "a list of names with numbers: the place in the line is the index")
    {
        CHECK(factions::GetMaxIndex() == 3);

        CHECK(factions::IdToIndex("actor") == 0);
        CHECK(factions::IdToIndex("stalker") == 1);
        CHECK(factions::IdToIndex("bandit") == 2); // пробелы вокруг имён и чисел отбрасываются
        CHECK(factions::IdToIndex("monster") == 3);

        const faction_data* bandit = factions::GetById("bandit");
        REQUIRE(bandit != nullptr);
        CHECK(bandit->index == 2);
        CHECK(bandit->team == 5);
        CHECK(factions::GetById("monster")->team == 9);
        CHECK(factions::GetById("actor")->team == 0);

        const faction_data* second = factions::GetByIndex(1);
        REQUIRE(second != nullptr);
        CHECK(second->id == "stalker");
        CHECK(factions::IndexToId(3, shared_str(), true) == "monster");

        // чего нет: с no_assert - «не найдено» и значение по умолчанию, без остановки игры
        CHECK(factions::GetById("military", true) == nullptr);
        CHECK(factions::IdToIndex("military", -1, true) == -1);
        CHECK(factions::IdToIndex("military", 77, true) == 77);
        CHECK(factions::GetByIndex(4, true) == nullptr);
        CHECK(factions::GetByIndex(-1, true) == nullptr);
        CHECK(factions::IndexToId(40, "nobody", true) == "nobody");

        // имена сравниваются с учётом регистра
        CHECK(factions::IdToIndex("Stalker", -1, true) == -1);
        CHECK(factions::IdToIndex("5", -1, true) == -1); // число в списке - не имя
    }

    TEST_CASE_FIXTURE(relations_fixture, "a list of bare names")
    {
        CHECK(zones::GetMaxIndex() == 2);
        CHECK(zones::IdToIndex("swamp") == 0);
        CHECK(zones::IdToIndex("forest") == 1);
        CHECK(zones::IdToIndex("town") == 2);
        CHECK(zones::GetByIndex(2)->id == "town");
        CHECK(zones::GetById("actor", true) == nullptr); // списки не смешиваются: у каждого класса своё хранилище
        CHECK(factions::GetById("swamp", true) == nullptr);
    }

    TEST_CASE_FIXTURE(relations_fixture, "a table of numbers: rows are found by name, columns go in the order of the list")
    {
        CIni_Table<int, factions> relations;
        relations.set_table_params("communities_relations"); // ширина не задана - таблица квадратная

        auto& table = relations.table();
        REQUIRE(table.size() == 4);
        for (const auto& row : table)
            REQUIRE(row.size() == 4);

        const int actor = factions::IdToIndex("actor"), stalker = factions::IdToIndex("stalker");
        const int bandit = factions::IdToIndex("bandit"), monster = factions::IdToIndex("monster");
        CHECK(table[actor][stalker] == 500);
        CHECK(table[stalker][actor] == 500);
        CHECK(table[stalker][stalker] == 1000);
        CHECK(table[stalker][bandit] == -1500);
        CHECK(table[bandit][bandit] == 1000);
        CHECK(table[bandit][actor] == -5000);
        CHECK(table[monster][monster] == 0);
        CHECK(table[actor][monster] == -5000);

        // таблица читается один раз; правка в памяти живёт до clear()
        table[actor][bandit] = 123;
        CHECK(&relations.table() == &table);
        CHECK(relations.table()[actor][bandit] == 123);
        relations.clear();
        CHECK(relations.table()[actor][bandit] == -5000);
    }

    TEST_CASE_FIXTURE(relations_fixture, "a table of a given width; missing cells are zero")
    {
        CIni_Table<float, factions> sympathy;
        sympathy.set_table_params("communities_sympathy", 1);
        auto& column = sympathy.table();
        REQUIRE(column.size() == 4);
        REQUIRE(column[0].size() == 1);
        CHECK(column[factions::IdToIndex("actor")][0] == doctest::Approx(0.f));
        CHECK(column[factions::IdToIndex("stalker")][0] == doctest::Approx(0.25f));
        CHECK(column[factions::IdToIndex("bandit")][0] == doctest::Approx(0.5f));
        CHECK(column[factions::IdToIndex("monster")][0] == doctest::Approx(1.f));

        // строки разной длины: недостающее - ноль, лишнее отбрасывается
        CIni_Table<int, factions> ragged;
        ragged.set_table_params("communities_short", 3);
        auto& rows = ragged.table();
        REQUIRE(rows.size() == 4);
        const auto row = [&](pcstr name)
        {
            return rows[factions::IdToIndex(name)];
        };
        REQUIRE(row("actor").size() == 3);
        CHECK(row("actor")[0] == 1);
        CHECK(row("actor")[1] == 2);
        CHECK(row("actor")[2] == 0);
        CHECK(row("stalker")[0] == 3);
        CHECK(row("stalker")[1] == 0);
        CHECK(row("bandit")[2] == 6);
        CHECK(row("monster")[2] == 10);
    }
}

TEST_SUITE("game_matrix_utils")
{
    TEST_CASE("difference of two placements: distance and angle")
    {
        const Fmatrix start = turned_y(0.f, 1.f, 2.f, 3.f);
        float distance = -1.f, angle = -1.f;

        get_diff_value(start, start, distance, angle);
        CHECK(distance == doctest::Approx(0.f).epsilon(0.001));
        CHECK(angle == doctest::Approx(0.f).epsilon(0.001));

        // сдвиг на (3, 0, 4) - пять метров, поворота нет
        get_diff_value(turned_y(0.f, 4.f, 2.f, 7.f), start, distance, angle);
        CHECK(distance == doctest::Approx(5.f).epsilon(0.001));
        CHECK(angle == doctest::Approx(0.f).epsilon(0.001));

        // поворот на месте: угол - без знака
        get_diff_value(turned_y(0.5f, 1.f, 2.f, 3.f), start, distance, angle);
        CHECK(distance == doctest::Approx(0.f).epsilon(0.001));
        CHECK(angle == doctest::Approx(0.5f).epsilon(0.001));
        get_diff_value(turned_y(-0.5f, 1.f, 2.f, 3.f), start, distance, angle);
        CHECK(angle == doctest::Approx(0.5f).epsilon(0.001));

        // сравнение с допусками: по сдвигу и по углу отдельно
        bool same_place = false, same_turn = false;
        cmp_matrix(same_place, same_turn, turned_y(0.5f, 4.f, 2.f, 7.f), start, 6.f, 0.1f);
        CHECK(same_place);
        CHECK_FALSE(same_turn);
        cmp_matrix(same_place, same_turn, turned_y(0.05f, 4.f, 2.f, 7.f), start, 1.f, 0.1f);
        CHECK_FALSE(same_place);
        CHECK(same_turn);
        CHECK(cmp_matrix(turned_y(0.05f, 1.5f, 2.f, 3.f), start, 1.f, 0.1f));
        CHECK_FALSE(cmp_matrix(turned_y(0.5f, 1.5f, 2.f, 3.f), start, 1.f, 0.1f));
    }

    TEST_CASE("a turn is clamped to the limit; the position stays")
    {
        Fmatrix placement = turned_y(0.5f, 1.f, 2.f, 3.f);
        CHECK(clamp_rotation(placement, 0.2f) == doctest::Approx(0.5f).epsilon(0.001)); // возвращает прежний угол
        CHECK(placement.c.similar(Fvector().set(1.f, 2.f, 3.f)));

        float distance = 0.f, angle = 0.f;
        get_diff_value(placement, turned_y(0.f, 1.f, 2.f, 3.f), distance, angle);
        CHECK(angle == doctest::Approx(0.2f).epsilon(0.001));
        // поворот остался в ту же сторону: до исходного положения - 0.3
        get_diff_value(placement, turned_y(0.5f, 1.f, 2.f, 3.f), distance, angle);
        CHECK(angle == doctest::Approx(0.3f).epsilon(0.001));

        // поворот в пределах - не трогается
        Fmatrix small = turned_y(0.1f, 0.f, 0.f, 0.f);
        CHECK(clamp_rotation(small, 0.2f) == doctest::Approx(0.1f).epsilon(0.001));
        get_diff_value(small, turned_y(0.1f, 0.f, 0.f, 0.f), distance, angle);
        CHECK(angle == doctest::Approx(0.f).epsilon(0.001));
    }

    TEST_CASE("a change of placement is clamped by the step of distance and angle")
    {
        const Fmatrix start = turned_y(0.f, 0.f, 0.f, 0.f);
        float distance = 0.f, angle = 0.f;

        // цель далеко: шаг не больше 1 м и 0.1 рад; «дошли» - нет
        Fmatrix far_target = turned_y(0.5f, 10.f, 0.f, 0.f);
        CHECK_FALSE(clamp_change(far_target, start, 1.f, 0.1f, 0.01f, 0.01f));
        get_diff_value(far_target, start, distance, angle);
        CHECK(distance == doctest::Approx(1.f).epsilon(0.001));
        CHECK(angle == doctest::Approx(0.1f).epsilon(0.001));
        CHECK(far_target.c.x == doctest::Approx(1.f).epsilon(0.001)); // сдвиг - в сторону цели

        // цель в пределах допуска: «дошли», цель не меняется
        Fmatrix near_target = turned_y(0.005f, 0.005f, 0.f, 0.f);
        const Fmatrix before = near_target;
        CHECK(clamp_change(near_target, start, 1.f, 0.1f, 0.01f, 0.01f));
        CHECK(near_target.c.similar(before.c));

        // близко по расстоянию, но угол больше допуска: ещё не дошли
        Fmatrix turned = turned_y(0.05f, 0.005f, 0.f, 0.f);
        CHECK_FALSE(clamp_change(turned, start, 1.f, 0.1f, 0.01f, 0.01f));
        get_diff_value(turned, start, distance, angle);
        CHECK(angle == doctest::Approx(0.05f).epsilon(0.001)); // шаг угла не превышен - угол цели сохранён
    }

    TEST_CASE("velocities from two placements")
    {
        Fvector linear, angular;

        // сдвиг на (2, 0, -4) за 2 с
        matrix_diff(linear, angular, turned_y(0.f, 1.f, 1.f, 1.f), turned_y(0.f, 3.f, 1.f, -3.f), 2.f);
        CHECK(linear.similar(Fvector().set(1.f, 0.f, -2.f), 0.001f));
        CHECK(angular.similar(Fvector().set(0.f, 0.f, 0.f), 0.001f));

        // малый поворот вокруг вертикали за 0.1 с: угловая скорость - по оси Y, величина - угол / время
        matrix_diff(linear, angular, turned_y(0.f, 0.f, 0.f, 0.f), turned_y(0.02f, 0.f, 0.f, 0.f), 0.1f);
        CHECK(linear.similar(Fvector().set(0.f, 0.f, 0.f), 0.001f));
        CHECK(_abs(angular.x) < 0.001f);
        CHECK(_abs(angular.z) < 0.001f);
        CHECK(_abs(angular.y) == doctest::Approx(0.2f).epsilon(0.01));

        linear_diff(linear, Fvector().set(4.f, 0.f, 0.f), Fvector().set(1.f, 0.f, 0.f), 0.5f);
        CHECK(linear.similar(Fvector().set(6.f, 0.f, 0.f), 0.001f));
    }
}
} // namespace game_tables_test
