// net1435: CInifile - разбор ltx из памяти и запись. На нём стоят все конфиги игры (system.ltx, предметы, профили
// игроков, сейвы SDK).
//
// Файловая система в тестах не поднята (main.cpp создаёт только память), поэтому всё идёт через IReader над строкой
// и CMemoryWriter: без #include и без чтения с диска. Поведение записано как есть, странности помечены.
#include "tests.h"

#include "Core/xrCore/FS.h"
#include "Core/xrCore/xr_ini.h"

#include <string>

namespace
{
// Текст ltx -> CInifile только для чтения. Строки текста разделяются \r\n, как в файлах игры.
struct ini_from_text
{
    std::string text;
    IReader reader;
    CInifile ini;

    explicit ini_from_text(const char* source) : text(source), reader(text.data(), text.size()), ini(&reader) {}
};

std::string str(pcstr value)
{
    return value ? value : "<null>";
}
} // namespace

TEST_SUITE("core_ini")
{
    TEST_CASE("sections and values are read; section names are lowercased, keys are not")
    {
        ini_from_text file("ignored = before any section\r\n"
                           "[Weapon]            ; comment after the header\r\n"
                           "name = ak 74\r\n"
                           "Cost = 1500\r\n"
                           "weight = 3.5\r\n"
                           "flag\r\n"
                           "empty =\r\n"
                           "\r\n"
                           "[other]\r\n"
                           "x = -7\r\n");
        const CInifile& ini = file.ini;

        CHECK(ini.section_count() == 2);
        CHECK(ini.section_exist("weapon"));
        CHECK(ini.section_exist("other"));
        CHECK_FALSE(ini.section_exist("missing"));
        // как есть: section_exist сравнивает точно, а имена хранятся в нижнем регистре; r_* имя секции приводят сами
        CHECK_FALSE(ini.section_exist("Weapon"));
        CHECK(ini.r_u32("WEAPON", "Cost") == 1500);

        CHECK(str(ini.r_string("weapon", "name")) == "ak74"); // пробелы вне кавычек выбрасываются
        CHECK(ini.r_float("weapon", "weight") == doctest::Approx(3.5f));
        CHECK(ini.r_s32("other", "x") == -7);

        CHECK(ini.line_exist("weapon", "Cost"));
        CHECK_FALSE(ini.line_exist("weapon", "cost"));    // ключи чувствительны к регистру
        CHECK_FALSE(ini.line_exist("missing", "Cost"));   // нет секции - не авария, а «нет»
        CHECK_FALSE(ini.line_exist("weapon", "ignored")); // строка до первой секции пропала

        // ключ без значения существует, значение - пустой указатель
        CHECK(ini.line_exist("weapon", "flag"));
        CHECK(ini.r_string("weapon", "flag") == nullptr);
        CHECK(ini.line_exist("weapon", "empty"));
        CHECK(ini.r_string("weapon", "empty") == nullptr);

        CHECK(ini.line_count("weapon") == 5);
        CHECK(ini.line_count("other") == 1);
    }

    TEST_CASE("comments are cut by ; and //, but not inside quotes")
    {
        ini_from_text file("; whole line\r\n"
                           "// whole line too\r\n"
                           "[s]\r\n"
                           "a = 1 ; tail\r\n"
                           "b = 2 // tail\r\n"
                           "c = \"semi ; colon\"\r\n"
                           "d = \"two words\"\r\n"
                           "path = a/b // note\r\n");
        const CInifile& ini = file.ini;

        CHECK(ini.line_count("s") == 5);
        CHECK(str(ini.r_string("s", "a")) == "1");
        CHECK(str(ini.r_string("s", "b")) == "2");
        CHECK(str(ini.r_string("s", "c")) == "\"semi ; colon\"");        // r_string кавычки оставляет
        CHECK(str(ini.r_string_wb("s", "c").c_str()) == "semi ; colon"); // r_string_wb снимает
        CHECK(str(ini.r_string_wb("s", "d").c_str()) == "two words");
        CHECK(str(ini.r_string_wb("s", "a").c_str()) == "1"); // без кавычек - как есть
        // как есть: «//» ищется только от ПЕРВОЙ косой черты в строке; если до комментария есть путь с «/»,
        // комментарий не отрезается и склеивается со значением
        CHECK(str(ini.r_string("s", "path")) == "a/b//note");
    }

    TEST_CASE("typed readers")
    {
        ini_from_text file("[t]\r\n"
                           "pos = 1.0, 2.5, -3\r\n"
                           "uv = 0.25, 4\r\n"
                           "yes1 = on\r\n"
                           "yes2 = TRUE\r\n"
                           "yes3 = yes\r\n"
                           "yes4 = 1\r\n"
                           "no1 = off\r\n"
                           "no2 = false\r\n"
                           "no3 = 0\r\n"
                           "small = 200\r\n"
                           "neg = -5\r\n");
        const CInifile& ini = file.ini;

        const Fvector3 pos = ini.r_fvector3("t", "pos");
        CHECK(pos.x == doctest::Approx(1.f));
        CHECK(pos.y == doctest::Approx(2.5f));
        CHECK(pos.z == doctest::Approx(-3.f));
        const Fvector2 uv = ini.r_fvector2("t", "uv");
        CHECK(uv.x == doctest::Approx(0.25f));
        CHECK(uv.y == doctest::Approx(4.f));

        CHECK(ini.r_bool("t", "yes1"));
        CHECK(ini.r_bool("t", "yes2")); // регистр значения не важен
        CHECK(ini.r_bool("t", "yes3"));
        CHECK(ini.r_bool("t", "yes4"));
        CHECK_FALSE(ini.r_bool("t", "no1"));
        CHECK_FALSE(ini.r_bool("t", "no2"));
        CHECK_FALSE(ini.r_bool("t", "no3"));

        CHECK(ini.r_u8("t", "small") == 200);
        CHECK(ini.r_s16("t", "neg") == -5);

        // значение по умолчанию, когда строки нет
        CHECK(READ_IF_EXISTS(&ini, r_u32, "t", "small", 9u) == 200);
        CHECK(READ_IF_EXISTS(&ini, r_u32, "t", "absent", 9u) == 9);
        CHECK(READ_IF_EXISTS(&ini, r_float, "nosuchsection", "absent", 1.5f) == doctest::Approx(1.5f));
    }

    TEST_CASE("lines of a section come sorted by key; a repeated key keeps the last value")
    {
        ini_from_text file("[s]\r\n"
                           "pear = 3\r\n"
                           "apple = 1\r\n"
                           "Zebra = 0\r\n"
                           "mango = 2\r\n"
                           "apple = 10\r\n");
        const CInifile& ini = file.ini;

        REQUIRE(ini.line_count("s") == 4);
        CHECK(str(ini.r_string("s", "apple")) == "10");

        // порядок - побайтовое сравнение ключей (заглавные раньше строчных), а не порядок в файле
        pcstr name = nullptr;
        pcstr value = nullptr;
        REQUIRE(ini.r_line("s", 0, &name, &value));
        CHECK(str(name) == "Zebra");
        REQUIRE(ini.r_line("s", 1, &name, &value));
        CHECK(str(name) == "apple");
        CHECK(str(value) == "10");
        REQUIRE(ini.r_line("s", 2, &name, &value));
        CHECK(str(name) == "mango");
        REQUIRE(ini.r_line("s", 3, &name, &value));
        CHECK(str(name) == "pear");
        CHECK_FALSE(ini.r_line("s", 4, &name, &value));
        CHECK_FALSE(ini.r_line("s", -1, &name, &value));
    }

    TEST_CASE("a section inherits its parents; own lines override, the last parent wins")
    {
        ini_from_text file("[base]\r\n"
                           "a = 1\r\n"
                           "b = 2\r\n"
                           "[mid]:base\r\n"
                           "b = 20\r\n"
                           "c = 30\r\n"
                           "[top]:mid, base ; two parents\r\n"
                           "c = 300\r\n");
        const CInifile& ini = file.ini;

        CHECK(ini.section_count() == 3);

        CHECK(ini.line_count("mid") == 3);
        CHECK(ini.r_u32("mid", "a") == 1);  // от родителя
        CHECK(ini.r_u32("mid", "b") == 20); // своё перекрывает
        CHECK(ini.r_u32("mid", "c") == 30);

        CHECK(ini.line_count("top") == 3);
        CHECK(ini.r_u32("top", "a") == 1);
        CHECK(ini.r_u32("top", "b") == 2); // base стоит в списке после mid и перекрывает его b = 20
        CHECK(ini.r_u32("top", "c") == 300);

        // родитель от наследника не меняется
        CHECK(ini.line_count("base") == 2);
        CHECK(ini.r_u32("base", "b") == 2);
    }

    TEST_CASE("values are written, saved to a stream and read back")
    {
        CInifile ini(nullptr, false, false, false); // для записи, без файла, без сохранения при разрушении
        ini.w_string("Main", "title", "\"two words\"");
        ini.w_string("main", "plain", "two words"); // как есть: без кавычек пробелы пропадают и при записи
        ini.w_u32("main", "count", 7);
        ini.w_s32("main", "delta", -3);
        ini.w_float("main", "ratio", 1.5f);
        ini.w_bool("main", "on", true);
        ini.w_bool("main", "off", false);
        Fvector3 pos;
        pos.set(1.f, 2.f, 3.f);
        ini.w_fvector3("other", "pos", pos);

        CHECK(ini.section_count() == 2);
        CHECK(ini.section_exist("main")); // имя секции при записи тоже в нижнем регистре
        CHECK(ini.r_u32("main", "count") == 7);
        CHECK(str(ini.r_string("main", "plain")) == "twowords");

        // перезапись существующей строки разрешается отдельно
        ini.set_override_names(true);
        ini.w_u32("main", "count", 8);
        CHECK(ini.r_u32("main", "count") == 8);
        CHECK(ini.line_count("main") == 7);

        ini.remove_line("main", "off");
        CHECK_FALSE(ini.line_exist("main", "off"));
        ini.remove_line("main", "never_was"); // нет строки - ничего не происходит
        ini.remove_line("nosection", "x");
        CHECK(ini.line_count("main") == 6);

        CMemoryWriter stream;
        ini.save_as(stream);
        const std::string saved(reinterpret_cast<const char*>(stream.pointer()), stream.size());
        CHECK(saved.rfind("[main]\r\n", 0) == 0); // секции по алфавиту, первая - main
        CHECK(saved.find("[other]\r\n") != std::string::npos);

        ini_from_text again(saved.c_str());
        const CInifile& back = again.ini;
        CHECK(back.section_count() == 2);
        CHECK(back.line_count("main") == 6);
        CHECK(str(back.r_string_wb("main", "title").c_str()) == "two words");
        CHECK(str(back.r_string("main", "plain")) == "twowords");
        CHECK(back.r_u32("main", "count") == 8);
        CHECK(back.r_s32("main", "delta") == -3);
        CHECK(back.r_float("main", "ratio") == doctest::Approx(1.5f));
        CHECK(back.r_bool("main", "on"));
        const Fvector3 read = back.r_fvector3("other", "pos");
        CHECK(read.x == doctest::Approx(1.f));
        CHECK(read.y == doctest::Approx(2.f));
        CHECK(read.z == doctest::Approx(3.f));
    }
}
