// net1435: разбор строк-списков xrCore (xr_trims): на них стоят ini, конфиги предметов и скрипты.
//
// Поведение записано как есть, включая странности, на которые опираются данные игры: пустой элемент обрывает
// счёт (_GetItemCount), _GetItems оставляет хвостовой разделитель. Ожидаемые значения получены прогоном настоящих
// функций, а не выведены из названий.
#include "tests.h"

#include "Core/xrCore/xr_trims.h"

#include <cstring>
#include <string>

TEST_SUITE("core_strings")
{
    TEST_CASE("_GetItemCount counts separated items")
    {
        CHECK(_GetItemCount("") == 0);
        CHECK(_GetItemCount(nullptr) == 0);
        CHECK(_GetItemCount("a") == 1);
        CHECK(_GetItemCount("a,b") == 2);
        CHECK(_GetItemCount("a|b|c", '|') == 3);
        CHECK(_GetItemCount("a,b,") == 2); // хвостовой разделитель элемента не добавляет
        CHECK(_GetItemCount(",a") == 2);   // ведущий - добавляет пустой
        CHECK(_GetItemCount("a,,b") == 2); // как есть: пустой элемент обрывает счёт, «b» не считается
        CHECK(_GetItemCount(",") == 1);
    }

    TEST_CASE("_GetItem takes an item by index, trims it, falls back to the default")
    {
        string256 item;
        CHECK(std::string(_GetItem("a, b ,c", 0, item)) == "a");
        CHECK(std::string(_GetItem("a, b ,c", 1, item)) == "b");
        CHECK(std::string(_GetItem("a, b ,c", 2, item)) == "c");
        CHECK(std::string(_GetItem("a, b ,c", 5, item, sizeof(item), ',', "def")) == "def");     // индекса нет
        CHECK(std::string(_GetItem("a, b ,c", 1, item, sizeof(item), ',', "", false)) == " b "); // без обрезки
        CHECK(std::string(_GetItem("x|y", 1, item, sizeof(item), '|')) == "y");
    }

    TEST_CASE("_Trim removes spaces and control characters at both ends")
    {
        string64 text;
        xr_strcpy(text, "  ab c  ");
        CHECK(std::string(_Trim(text)) == "ab c"); // внутренний пробел остаётся
        xr_strcpy(text, "\t x\r\n");
        CHECK(std::string(_Trim(text)) == "x"); // всё с кодом не больше пробела
        xr_strcpy(text, "   ");
        CHECK(std::string(_Trim(text)) == "");
        xr_strcpy(text, "  ab");
        CHECK(std::string(_TrimLeft(text)) == "ab");
        xr_strcpy(text, "ab  ");
        CHECK(std::string(_TrimRight(text)) == "ab");
        xr_strcpy(text, "\"q\"");
        CHECK(std::string(_Trim(text, '"')) == "q"); // свой символ обрезки
    }

    TEST_CASE("_TrimRight leaves nothing of a blank string and stays inside the buffer")
    {
        // net1435: было - от строки из одних пробелов оставался один пробел, а у пустой строки ноль писался в байт
        // ЗА её концом (в буфере из одного символа - за границей буфера).
        string16 blank;
        xr_strcpy(blank, "   ");
        CHECK(std::string(_TrimRight(blank)) == "");

        char guarded[2] = { 0, 'Z' }; // пустая строка, за ней сторожевой байт
        _TrimRight(guarded);
        CHECK(guarded[0] == 0);
        CHECK(guarded[1] == 'Z');
        _Trim(guarded);
        CHECK(guarded[1] == 'Z');
    }

    TEST_CASE("_GetItems and _ReplaceItem work on item ranges")
    {
        string256 out;
        CHECK(std::string(_GetItems("a,b,c,d", 1, 3, out)) == "b,c,"); // как есть: с хвостовым разделителем
        CHECK(std::string(_GetItems("a,b,c,d", 0, 1, out)) == "a,");
        CHECK(std::string(_ReplaceItem("a,b,c", 0, "X", out, ',')) == "X,b,c");
        CHECK(std::string(_ReplaceItem("a,b,c", 1, "X", out, ',')) == "a,X,c");
        CHECK(std::string(_ReplaceItem("a,b,c", 2, "X", out, ',')) == "a,b,X");
    }

    TEST_CASE("_SetPos, _CopyVal and _ChangeSymbol")
    {
        CHECK(std::string(_SetPos("a,b,c", 2)) == "c");
        CHECK(std::string(_SetPos("a,b,c", 0)) == "a,b,c");
        CHECK(_SetPos("a,b,c", 5) == nullptr); // разделителей меньше, чем просили
        string64 value;
        CHECK(std::string(_CopyVal("abc,def", value)) == "abc");
        CHECK(std::string(_CopyVal("abc", value)) == "abc");
        string64 path;
        xr_strcpy(path, "a\\b\\c");
        CHECK(std::string(_ChangeSymbol(path, '\\', '/')) == "a/b/c");
    }

    TEST_CASE("_SequenceToList splits and drops blanks; _ListToSequence joins")
    {
        xr_vector<xr_string> list;
        _SequenceToList(list, "a, b ,c");
        REQUIRE(list.size() == 3);
        CHECK(list[0] == "a");
        CHECK(list[1] == "b");
        CHECK(list[2] == "c");
        _SequenceToList(list, "");
        CHECK(list.empty());
        _SequenceToList(list, "x|y", '|');
        REQUIRE(list.size() == 2);
        CHECK(list[1] == "y");

        const xr_vector<xr_string> parts{ "one", "two", "three" };
        CHECK(_ListToSequence(parts) == "one,two,three");
        CHECK(_ListToSequence(xr_vector<xr_string>{}) == "");
    }
}
