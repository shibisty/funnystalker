// net1435 (пакет 4): XMLDocument (разбор XML поверх tinyxml) и журнал xrCore.
//
// На XMLDocument стоят окна старого интерфейса, тексты, задания, диалоги. Здесь - разбор из строки (Set), без
// файловой системы; загрузка с диска с #include проверяется в test_core_fs.cpp, где файловая система поднята.
// Журнал: Msg/Log режут текст на строки и отдают каждую подписчику (так консоль и SDK получают строки журнала).
#include "tests.h"

#include "Core/xrCore/XML/XMLDocument.hpp"

#include <string>
#include <vector>

namespace
{
const char* const sample_xml = "<root>\r\n"
                               "  <!-- a comment -->\r\n"
                               "  <window x=\"10\" y=\"20.5\" name=\"main\">\r\n"
                               "    <title>Hello   world</title>\r\n"
                               "    <size>42</size>\r\n"
                               "    <scale>1.5</scale>\r\n"
                               "    <button id=\"ok\" width=\"100\"/>\r\n"
                               "    <button id=\"cancel\" width=\"80\"/>\r\n"
                               "  </window>\r\n"
                               "  <window name=\"second\"><title>Other</title></window>\r\n"
                               "  <empty/>\r\n"
                               "</root>\r\n";

std::string str(pcstr value)
{
    return value ? value : "<null>";
}
} // namespace

TEST_SUITE("core_xml")
{
    TEST_CASE("text and numbers are read by a path of tag names")
    {
        XMLDocument xml;
        REQUIRE(xml.Set(sample_xml, false));
        REQUIRE_FALSE(xml.IsErrored());
        REQUIRE(xml.GetRoot() != nullptr);
        CHECK(str(xml.GetRoot()->Value()) == "root"); // корень - первый элемент документа; пути считаются от него

        CHECK(str(xml.Read("window:title", 0, "def")) == "Hello world"); // пробелы внутри текста сжимаются
        CHECK(xml.ReadInt("window:size", 0, -1) == 42);
        CHECK(xml.ReadFlt("window:scale", 0, -1.f) == doctest::Approx(1.5f));

        // номер относится к ПЕРВОМУ имени пути: «второе окно, его заголовок»
        CHECK(str(xml.Read("window:title", 1, "def")) == "Other");
        CHECK(str(xml.Read("window:title", 2, "def")) == "def"); // третьего окна нет

        // нет узла, нет текста, внутри не текст - значение по умолчанию
        CHECK(str(xml.Read("window:missing", 0, "def")) == "def");
        CHECK(str(xml.Read("missing:title", 0, "def")) == "def");
        CHECK(str(xml.Read("empty", 0, "def")) == "def");
        CHECK(str(xml.Read("window", 0, "def")) == "def");
        CHECK(xml.ReadInt("window:missing", 0, -1) == -1);
        CHECK(xml.ReadFlt("window:missing", 0, -1.f) == -1.f);
        CHECK(xml.ReadInt("window:size", 1, -1) == -1); // у второго окна size нет
    }

    TEST_CASE("attributes")
    {
        XMLDocument xml;
        REQUIRE(xml.Set(sample_xml, false));

        CHECK(str(xml.ReadAttrib("window", 0, "name")) == "main");
        CHECK(str(xml.ReadAttrib("window", 1, "name")) == "second");
        CHECK(xml.ReadAttribInt("window", 0, "x") == 10);
        CHECK(xml.ReadAttribFlt("window", 0, "y") == doctest::Approx(20.5f));
        CHECK(str(xml.ReadAttrib("window:button", 0, "id")) == "ok");

        // нет атрибута или узла - значение по умолчанию (для строк по умолчанию пустая строка, не nullptr)
        CHECK(str(xml.ReadAttrib("window", 0, "missing")) == "");
        CHECK(str(xml.ReadAttrib("window", 0, "missing", "def")) == "def");
        CHECK(str(xml.ReadAttrib("missing", 0, "name", "def")) == "def");
        CHECK(xml.ReadAttribInt("window", 1, "x", -7) == -7);
        CHECK(xml.ReadAttribFlt("window", 1, "y", 2.5f) == 2.5f);
    }

    TEST_CASE("navigation, counting and search")
    {
        XMLDocument xml;
        REQUIRE(xml.Set(sample_xml, false));

        CHECK(xml.GetNodesNum(static_cast<pcstr>(nullptr), size_t(0), "window") == 2); // без пути - от корня
        CHECK(xml.GetNodesNum("window", 0, "button") == 2);
        CHECK(xml.GetNodesNum("window", 1, "button") == 0);
        CHECK(xml.GetNodesNum(xml.GetRoot(), nullptr) == 4); // без имени - все дети, считая комментарий
        CHECK(xml.GetNodesNum(xml.GetRoot(), nullptr, false) == 3);

        XML_NODE window = xml.NavigateToNode("window", 0);
        REQUIRE(window != nullptr);
        CHECK(xml.NavigateToNode("window", 5) == nullptr);
        CHECK(xml.NavigateToNode("window:button:deeper", 0) == nullptr);

        // вторую кнопку путём от корня не взять (номер - у первого имени): только от узла окна
        XML_NODE cancel = xml.NavigateToNode(window, "button", 1);
        REQUIRE(cancel != nullptr);
        CHECK(str(xml.ReadAttrib(cancel, "id", "")) == "cancel");
        CHECK(xml.ReadAttribInt(cancel, "width", 0) == 80);

        XML_NODE second = xml.NavigateToNodeWithAttribute("window", "name", "second");
        REQUIRE(second != nullptr);
        CHECK(str(xml.Read(second, "title", 0, "def")) == "Other");
        CHECK(xml.NavigateToNodeWithAttribute("window", "name", "third") == nullptr);

        XML_NODE found = xml.SearchForAttribute(window, "button", "id", "cancel");
        CHECK(found == cancel);
        CHECK(xml.SearchForAttribute(window, "button", "id", "nothing") == nullptr);

        // значения атрибута у одноимённых узлов: повторов нет - nullptr, есть - повторившееся значение
        CHECK(xml.CheckUniqueAttrib(window, "button", "id") == nullptr);
        CHECK(xml.CheckUniqueAttrib(xml.GetRoot(), "window", "name") == nullptr);
        XMLDocument twins;
        REQUIRE(twins.Set("<r><b id=\"a\"/><b id=\"c\"/><b id=\"a\"/></r>", false));
        CHECK(str(twins.CheckUniqueAttrib(twins.GetRoot(), "b", "id")) == "a");
    }

    TEST_CASE("local root narrows the paths; reparsing and clearing drop the old roots")
    {
        XMLDocument xml;
        REQUIRE(xml.Set(sample_xml, false));

        XML_NODE second = xml.NavigateToNode("window", 1);
        REQUIRE(second != nullptr);
        xml.SetLocalRoot(second);
        CHECK(str(xml.Read("title", 0, "def")) == "Other"); // путь теперь от местного корня
        CHECK(str(xml.Read("window:title", 0, "def")) == "def");
        xml.SetLocalRoot(nullptr);
        CHECK(str(xml.Read("window:title", 0, "def")) == "Hello world");

        // Новый разбор заменяет все узлы: местный корень прежнего документа держать нельзя, он сбрасывается.
        // net1435: было - Set() не очищал документ, новые узлы дописывались к старым, корнем оставался первый
        // документ, и все чтения после повторного Set()/Load() шли по старому тексту.
        xml.SetLocalRoot(second);
        REQUIRE(xml.Set("<other><a>1</a></other>", false));
        CHECK(xml.GetLocalRoot() == nullptr);
        CHECK(xml.ReadInt("a", 0, -1) == 1);
        CHECK(str(xml.Read("window:title", 0, "def")) == "def");

        xml.SetLocalRoot(xml.GetRoot());
        xml.ClearInternal();
        CHECK(xml.GetRoot() == nullptr);
        CHECK(xml.GetLocalRoot() == nullptr);
    }

    TEST_CASE("broken xml is reported, not fatal on request")
    {
        XMLDocument xml;
        CHECK_FALSE(xml.Set("<a><b></a>", false));
        CHECK(xml.IsErrored());
        CHECK(str(xml.GetErrorDesc()) != "");

        // тот же документ можно разобрать заново
        CHECK(xml.Set("<a><b>7</b></a>", false));
        CHECK(xml.ReadInt("b", 0, -1) == 7);
    }
}

namespace
{
struct log_capture
{
    std::vector<std::string> lines;
    LogCallback previous;
    bool previous_exec;

    log_capture() : previous(SetLogCB(LogCallback(&log_capture::on_line, this))), previous_exec(LogExecCB)
    {
        LogExecCB = true;
    }

    ~log_capture()
    {
        SetLogCB(previous);
        LogExecCB = previous_exec;
    }

    static void on_line(void* context, const char* line)
    {
        static_cast<log_capture*>(context)->lines.emplace_back(line);
    }
};
} // namespace

TEST_SUITE("core_log")
{
    TEST_CASE("Msg formats, splits by lines and hands each line to the subscriber")
    {
        log_capture capture;
        const size_t stored_before = LogFile.size();

        Msg("value %d of %s", 5, "ten");
        REQUIRE(capture.lines.size() == 1);
        CHECK(capture.lines[0] == "value 5 of ten");

        Msg("first\nsecond");
        REQUIRE(capture.lines.size() == 3);
        CHECK(capture.lines[1] == "first");
        CHECK(capture.lines[2] == "second");

        // пустая строка внутри текста становится строкой из одного пробела; пустое сообщение не пишется вовсе
        Log("a\n\nb");
        REQUIRE(capture.lines.size() == 6);
        CHECK(capture.lines[3] == "a");
        CHECK(capture.lines[4] == " ");
        CHECK(capture.lines[5] == "b");
        Msg("%s", "");
        CHECK(capture.lines.size() == 6);

        // те же строки лежат в памяти журнала
        REQUIRE(LogFile.size() == stored_before + 6);
        CHECK(LogFile.back() == "b");
    }

    TEST_CASE("Log with a value appends it after a space")
    {
        log_capture capture;
        Log("text", "more");
        Log("int", -5);
        Log("unsigned", 7u);
        Log("float", 1.5f);
        Fvector point;
        point.set(1.f, 2.f, 3.f);
        Log("point", point);
        Log("no value", static_cast<pcstr>(nullptr));

        REQUIRE(capture.lines.size() == 6);
        CHECK(capture.lines[0] == "text more");
        CHECK(capture.lines[1] == "int -5");
        CHECK(capture.lines[2] == "unsigned 7");
        CHECK(capture.lines[3] == "float 1.500000");
        CHECK(capture.lines[4] == "point (1.000000,2.000000,3.000000)");
        CHECK(capture.lines[5] == "no value");
    }

    TEST_CASE("the subscriber can be switched off and replaced")
    {
        log_capture outer;
        {
            log_capture inner;
            Msg("to inner");
            CHECK(inner.lines.size() == 1);
            CHECK(outer.lines.empty()); // подписчик один: новый заменяет прежнего
        }
        Msg("to outer");
        REQUIRE(outer.lines.size() == 1); // прежний возвращён
        CHECK(outer.lines[0] == "to outer");

        LogExecCB = false;
        Msg("silent");
        CHECK(outer.lines.size() == 1); // выключатель: строка в журнал идёт, подписчику - нет
        CHECK(LogFile.back() == "silent");
        LogExecCB = true;
    }
}
