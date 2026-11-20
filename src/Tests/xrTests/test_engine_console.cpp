// net1435 (пакет 6): консоль xrEngine - команды-переменные и разбор строки команды.
//
// Через консольные команды идут все настройки движка: user.ltx, меню настроек, SDK, скрипты (get_console). Здесь -
// классы команд сами по себе (проверка значения, строка состояния, подсказки) и CConsole без графики: регистрация,
// выполнение строки, чтение значений, правило «клиенту - только свои команды».
#include "tests.h"

#include "Engine/xrEngine/engine_api.h"

// Порядок важен: заголовки движка рассчитаны на общий stdafx и сами нужное не включают.
// clang-format off
#include "Engine/xrEngine/pure.h"
#include "Engine/xrEngine/defines.h"
#include "Engine/xrEngine/EventAPI.h"
#include "Engine/xrEngine/IInputReceiver.h"
struct ImGuiInputTextCallbackData;
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h"
// clang-format on

#include <cstring>
#include <string>
#include <vector>

namespace
{
// Строки журнала за время жизни объекта: команды сообщают об ошибках только через журнал.
struct console_log
{
    std::vector<std::string> lines;
    LogCallback previous;
    bool previous_exec;

    console_log() : previous(SetLogCB(LogCallback(&console_log::on_line, this))), previous_exec(LogExecCB)
    {
        LogExecCB = true;
    }

    ~console_log()
    {
        SetLogCB(previous);
        LogExecCB = previous_exec;
    }

    static void on_line(void* context, const char* line)
    {
        static_cast<console_log*>(context)->lines.emplace_back(line);
    }

    bool has(const char* part) const
    {
        for (const std::string& line : lines)
            if (line.find(part) != std::string::npos)
                return true;
        return false;
    }
};

std::string status(IConsole_Command& command)
{
    IConsole_Command::TStatus text;
    command.GetStatus(text);
    return text;
}

std::string info(IConsole_Command& command)
{
    IConsole_Command::TInfo text;
    command.Info(text);
    return text;
}

std::vector<std::string> tips(IConsole_Command& command)
{
    IConsole_Command::vecTips list;
    command.fill_tips(list, 0);
    std::vector<std::string> result;
    for (const shared_str& tip : list)
        result.emplace_back(tip.c_str() ? tip.c_str() : "");
    return result;
}

// Консоль без графики и без Initialize(): только таблица команд и разбор строки. Объект намеренно не разрушается:
// деструктор отписывает обработчик событий, на который подписывает только Initialize().
struct console_sandbox
{
    CConsole* console;
    CConsole* saved_console;
    bool saved_sdk_mode;
    console_log log;

    console_sandbox() : console(xr_new<CConsole>()), saved_console(Console), saved_sdk_mode(SdkMode)
    {
        Console = console; // команды при разрушении сами снимают себя с регистрации в Console
    }

    ~console_sandbox()
    {
        Console = saved_console;
        SdkMode = saved_sdk_mode;
    }
};
} // namespace

TEST_SUITE("engine_console")
{
    TEST_CASE("mask command switches one bit by on/off/1/0")
    {
        console_log log;
        Flags32 flags;
        flags.assign(0x10);
        CCC_Mask command("test_mask", &flags, 0x4);

        CHECK_FALSE(command.GetValue());
        CHECK(status(command) == "off");
        command.Execute("on");
        CHECK(flags.get() == 0x14); // чужие биты не тронуты
        CHECK(status(command) == "on");
        command.Execute("0");
        CHECK(flags.get() == 0x10);
        command.Execute("1");
        CHECK(command.GetValue());
        command.Execute("off");
        CHECK_FALSE(command.GetValue());
        CHECK(tips(command) == std::vector<std::string>{ "off (current) [on/off]" });

        // неверный аргумент: значение прежнее, в журнале - имя команды и допустимые значения
        command.Execute("yes");
        CHECK_FALSE(command.GetValue());
        CHECK(log.has("Invalid syntax in call to 'test_mask'"));
        CHECK(log.has("Valid arguments: 'on/off' or '1/0'"));
        command.Execute("ON"); // регистр важен
        CHECK_FALSE(command.GetValue());
    }

    TEST_CASE("toggle command flips the bit on every call")
    {
        console_log log;
        Flags32 flags;
        flags.zero();
        CCC_ToggleMask command("test_toggle", &flags, 0x2);
        command.Execute("");
        CHECK(command.GetValue());
        CHECK(log.has("test_toggle is on"));
        command.Execute("anything");
        CHECK_FALSE(command.GetValue());
        CHECK(log.has("test_toggle is off"));
    }

    TEST_CASE("integer command keeps the value inside its range")
    {
        console_log log;
        int value = 5;
        CCC_Integer command("test_int", &value, 1, 10);

        command.Execute("7");
        CHECK(value == 7);
        command.Execute("1");
        CHECK(value == 1); // границы входят
        command.Execute("10");
        CHECK(value == 10);
        command.Execute("11");
        CHECK(value == 10);
        command.Execute("0");
        CHECK(value == 10);
        CHECK(log.has("Valid arguments: integer value in range [1,10]"));
        command.Execute("abc"); // не число читается как 0 - вне диапазона
        CHECK(value == 10);
        command.Execute("3.9"); // дробь отбрасывается
        CHECK(value == 3);

        CHECK(status(command) == "3");
        int low = 0, high = 0;
        command.GetBounds(low, high);
        CHECK(low == 1);
        CHECK(high == 10);
        CHECK(tips(command).front() == "3 (current) [1,10]");

        // как есть: если 0 входит в диапазон, любой мусор молча становится нулём
        int loose = 5;
        CCC_Integer zero_based("test_int0", &loose, 0, 10);
        zero_based.Execute("abc");
        CHECK(loose == 0);
    }

    TEST_CASE("float command: range with a small tolerance, status without trailing zeros")
    {
        console_log log;
        float value = 0.5f;
        CCC_Float command("test_float", &value, 0.f, 2.f);

        command.Execute("1.25");
        CHECK(value == doctest::Approx(1.25f));
        CHECK(status(command) == "1.25");
        command.Execute("2");
        CHECK(value == 2.f);
        CHECK(status(command) == "2."); // как есть: нули срезаны, точка остаётся
        command.Execute("2.5");
        CHECK(value == 2.f);
        command.Execute("-0.1");
        CHECK(value == 2.f);
        CHECK(log.has("Valid arguments: float value in range [0.000,2.000]"));
        command.Execute("0");
        CHECK(value == 0.f);
        CHECK(status(command) == "0.");

        float low = -1.f, high = -1.f;
        command.GetBounds(low, high);
        CHECK(low == 0.f);
        CHECK(high == 2.f);
    }

    TEST_CASE("token command: a value from a named list")
    {
        console_log log;
        const xr_token modes[] = {
            {    "low", 1 },
            { "Medium", 2 },
            {   "high", 7 },
            {  nullptr, 0 }
        };
        u32 value = 1;
        CCC_Token command("test_token", &value, modes);

        command.Execute("high");
        CHECK(value == 7);
        command.Execute("MEDIUM"); // имя без учёта регистра
        CHECK(value == 2);
        CHECK(status(command) == "Medium");
        CHECK(info(command) == "low/Medium/high");
        CHECK(tips(command) == std::vector<std::string>{ "Medium (current)", "low", "Medium", "high" });

        command.Execute("ultra");
        CHECK(value == 2);
        CHECK(log.has("Invalid syntax in call to 'test_token'"));

        value = 99; // значение, которого нет в списке
        CHECK(status(command) == "?");
        CHECK(tips(command).front() == "--- (current)");
    }

    TEST_CASE("token command: a long list does not overflow the description")
    {
        // net1435: было - длина разделителей «/» и хвоста «...» в остатке буфера не учитывалась: список из шести
        // имён по 50 символов давал строку в 258 символов при буфере 256 (в сборке MSVC - аварийная остановка
        // в strcat_s). Теперь описание обрывается многоточием и всегда помещается.
        static const char* const long_names[] = {
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
            "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
            "cccccccccccccccccccccccccccccccccccccccccccccccccc",
            "dddddddddddddddddddddddddddddddddddddddddddddddddd",
            "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
            "ffffffffffffffffffffffffffffffffffffffffffffffffff",
            "gggggggggggggggggggggggggggggggggggggggggggggggggg",
        };
        xr_token many[8];
        for (int i = 0; i < 7; ++i)
            many[i] = xr_token(long_names[i], i);
        many[7] = xr_token(nullptr, 0);

        u32 value = 0;
        CCC_Token command("test_token_long", &value, many);
        const std::string text = info(command);
        CHECK(text.size() < sizeof(IConsole_Command::TInfo));
        CHECK(text.rfind(long_names[0], 0) == 0); // начинается с первого имени
        CHECK(text.size() >= 3);
        CHECK(text.substr(text.size() - 3) == "..."); // и честно обрывается
        CHECK(text.find(long_names[6]) == std::string::npos);
    }

    TEST_CASE("vector command accepts 'x,y,z' and '(x,y,z)' inside a box")
    {
        console_log log;
        Fvector value, low, high;
        value.set(0, 0, 0);
        low.set(-1, -1, -1);
        high.set(10, 10, 10);
        CCC_Vector3 command("test_vec", &value, low, high);

        command.Execute("1,2,3");
        CHECK(value.similar(Fvector().set(1, 2, 3)));
        command.Execute("(4, 5, 6)");
        CHECK(value.similar(Fvector().set(4, 5, 6)));
        command.Execute("1,2"); // не хватает числа
        CHECK(value.similar(Fvector().set(4, 5, 6)));
        command.Execute("1,2,11"); // вне ящика
        CHECK(value.similar(Fvector().set(4, 5, 6)));
        command.Execute("-2,0,0");
        CHECK(value.similar(Fvector().set(4, 5, 6)));
        CHECK(status(command) == "(4.000000, 5.000000, 6.000000)");
        CHECK(command.GetValuePtr() == &value);
    }

    TEST_CASE("string command copies no more than its buffer holds")
    {
        char buffer[8] = "init";
        CCC_String command("test_str", buffer, static_cast<int>(sizeof(buffer)));
        CHECK(status(command) == "init");
        command.Execute("abc");
        CHECK(std::string(buffer) == "abc");
        command.Execute("0123456789"); // длиннее буфера: обрезается, завершающий ноль на месте
        CHECK(std::string(buffer) == "0123456");
        CHECK(info(command) == "string with up to 8 characters");
        CHECK(tips(command).front() == "0123456");
    }

    TEST_CASE("recent arguments: no repeats, ten at most, newest first in the tips")
    {
        int value = 0;
        CCC_Integer command("test_lru", &value, 0, 100);
        command.add_to_LRU("5");
        command.add_to_LRU("7");
        command.add_to_LRU("5"); // повтор не добавляется и вперёд не поднимается
        command.add_to_LRU("");
        CHECK(tips(command) == std::vector<std::string>{ "0 (current) [0,100]", "7", "5" });

        for (int i = 10; i < 22; ++i)
            command.add_to_LRU(std::to_string(i).c_str());
        const std::vector<std::string> list = tips(command);
        REQUIRE(list.size() == 11); // текущее значение и десять последних
        CHECK(list[1] == "21");
        CHECK(list[10] == "12"); // «5», «7», «10», «11» вытеснены
    }

    TEST_CASE_FIXTURE(console_sandbox, "console runs a command line and answers questions about values")
    {
        int number = 5;
        float ratio = 0.5f;
        Flags32 flags;
        flags.zero();
        u32 mode = 1;
        const xr_token modes[] = {
            {   "low", 1 },
            {  "high", 7 },
            { nullptr, 0 }
        };
        Fvector point;
        point.set(1, 2, 3);
        CCC_Integer number_command("test_number", &number, 0, 100);
        CCC_Float ratio_command("test_ratio", &ratio, 0.f, 4.f);
        CCC_Mask flag_command("test_flag", &flags, 0x1);
        CCC_Token mode_command("test_mode", &mode, modes);
        CCC_Vector3 point_command("test_point", &point, Fvector().set(-10, -10, -10), Fvector().set(10, 10, 10));
        console->AddCommand(&number_command);
        console->AddCommand(&ratio_command);
        console->AddCommand(&flag_command);
        console->AddCommand(&mode_command);
        console->AddCommand(&point_command);

        CHECK(console->GetCommand("test_number") == &number_command);
        CHECK(console->GetCommand("no_such_command") == nullptr);

        console->Execute("test_number 42");
        CHECK(number == 42);
        console->Execute("   test_number     17   "); // лишние пробелы снимаются
        CHECK(number == 17);
        console->Execute("test_ratio 1.5");
        CHECK(ratio == doctest::Approx(1.5f));
        console->Execute("test_flag on");
        CHECK(flags.test(0x1));
        console->Execute("test_mode high");
        CHECK(mode == 7);
        console->Execute("test_point 4,5,6");
        CHECK(point.similar(Fvector().set(4, 5, 6)));

        // команда без аргумента ничего не меняет и печатает текущее значение
        console->Execute("test_number");
        CHECK(number == 17);
        CHECK(log.has("- test_number 17"));
        console->Execute("");
        console->Execute("no_such_command 1");
        CHECK(log.has("Unknown command:"));

        int low = -1, high = -1;
        CHECK(console->GetInteger("test_number", low, high) == 17);
        CHECK(low == 0);
        CHECK(high == 100);
        CHECK(console->GetInteger("test_flag", low, high) == 1); // флаг читается и как целое 0/1
        CHECK(high == 1);
        float flow = -1.f, fhigh = -1.f;
        CHECK(console->GetFloat("test_ratio", flow, fhigh) == doctest::Approx(1.5f));
        CHECK(fhigh == 4.f);
        CHECK(console->GetBool("test_flag"));
        CHECK(console->GetBool("test_number")); // целое не ноль - истина
        CHECK_FALSE(console->GetBool("no_such_command"));
        CHECK(std::string(console->GetString("test_number")) == "17");
        CHECK(std::string(console->GetToken("test_mode")) == "high");
        CHECK(console->GetXRToken("test_mode") == modes);
        CHECK(console->GetXRToken("test_number") == nullptr);
        CHECK(console->GetString("no_such_command") == nullptr);
        CHECK(console->GetFVectorPtr("test_point") == &point);
        CHECK(console->GetFloat("test_number", flow, fhigh) == 0.f); // не тот вид команды - ноль
    }

    TEST_CASE_FIXTURE(console_sandbox, "typed commands outside the client list work only in SDK mode")
    {
        int sdk_only = 1;
        int client = 1;
        CCC_Integer sdk_command("test_sdk_only_command", &sdk_only, 0, 100);
        CCC_Integer client_command("anim_ozz", &client, 0, 100); // имя из перечня команд клиента
        console->AddCommand(&sdk_command);
        console->AddCommand(&client_command);

        CHECK(CConsole::IsClientCommand("anim_ozz"));
        CHECK_FALSE(CConsole::IsClientCommand("test_sdk_only_command"));

        // «набрано в консоли» (ExecuteCommand) в процессе без -sdk
        SdkMode = false;
        console->ExecuteCommand("test_sdk_only_command 9");
        CHECK(sdk_only == 1);
        CHECK(log.has("SDK-only command:"));
        console->ExecuteCommand("anim_ozz 9");
        CHECK(client == 9);

        // вызов из кода движка (Execute) правилом не ограничен
        console->Execute("test_sdk_only_command 5");
        CHECK(sdk_only == 5);

        // строка из cfg-файла (CfgDepth > 0) ограничена и запоминается, чтобы cfg_save её не потерял
        console->CfgDepth = 1;
        console->Execute("test_sdk_only_command 6");
        CHECK(sdk_only == 5);
        CHECK(console->SkippedCfgLines["test_sdk_only_command"] == "test_sdk_only_command 6");
        console->Execute("unknown_setting 3");
        CHECK(console->UnknownCfgLines["unknown_setting"] == "unknown_setting 3");
        console->CfgDepth = 0;

        SdkMode = true;
        console->ExecuteCommand("test_sdk_only_command 9");
        CHECK(sdk_only == 9);
        // набранный аргумент попал в недавние
        IConsole_Command::vecTips list;
        sdk_command.fill_tips(list, 0);
        REQUIRE(list.size() == 2);
        CHECK(std::string(list[1].c_str()) == "9");
    }

    TEST_CASE_FIXTURE(console_sandbox, "a destroyed command leaves the console")
    {
        int value = 0;
        {
            CCC_Integer command("test_scoped", &value, 0, 10);
            console->AddCommand(&command);
            CHECK(console->GetCommand("test_scoped") == &command);
        }
        CHECK(console->GetCommand("test_scoped") == nullptr);
        console->Execute("test_scoped 3"); // уже неизвестная команда, а не обращение к разрушенному объекту
        CHECK(value == 0);
        CHECK(log.has("Unknown command:"));
    }
}
