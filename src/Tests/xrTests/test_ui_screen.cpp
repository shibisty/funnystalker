// net1437 (UI2a): xrUI - блюпринты экранов интерфейса (doc/ui_split_plan.md).
//
// Экран - данные: документ RmlUi, модели показа, которые он вправе читать, намерения, которые вправе слать, слой,
// режим ввода. Тест проверяет разбор описаний и реестр: наследование заготовок, отбраковку негодных описаний без
// остановки, права экрана, сверку с тем, что зарегистрировала игра. Рендер и RmlUi не нужны.
#include "tests.h"

// clang-format off
#include "Engine/UI/xrUI/screen/screen_blueprint.h"
// clang-format on

#include <algorithm>
#include <string>

namespace ui_screen_test
{
namespace screen = xray::ui::screen;

// Текст ltx -> CInifile только для чтения. Строки разделяются \r\n, как в файлах игры.
struct screens_text
{
    std::string text;
    IReader reader;
    CInifile ini;
    screen::Registry registry;
    xr_vector<xr_string> problems;
    u32 accepted;

    explicit screens_text(const char* source) : text(source), reader(text.data(), text.size()), ini(&reader)
    {
        accepted = registry.load(ini, problems);
    }

    bool has_problem(const char* part) const
    {
        return std::any_of(problems.begin(), problems.end(),
            [&](const xr_string& line)
            {
                return line.find(part) != xr_string::npos;
            });
    }
};

constexpr pcstr sample = "[kind_hud]\r\n"
                         "layer = hud\r\n"
                         "input = passive\r\n"
                         "[kind_game]\r\n"
                         "layer = game\r\n"
                         "input = cursor\r\n"
                         "[hud]:kind_hud\r\n"
                         "document = hud/hud.rml\r\n"
                         "models = hud, minimap, statics\r\n"
                         "[inventory]:kind_game\r\n"
                         "document = inventory/inventory.rml\r\n"
                         "models = actor, inventory\r\n"
                         "actions = inventory\r\n"
                         "title = backpack\r\n"
                         "[trade]:kind_game\r\n"
                         "document = trade/trade.rml\r\n"
                         "models = trade , actor,, trade\r\n" // пробелы, пустой элемент, повтор
                         "actions = trade, inventory\r\n"
                         "[bare]\r\n"
                         "document = test/test.rml\r\n";

TEST_SUITE("ui_screen")
{
    TEST_CASE("a section with a document is a screen; a section without one is a template to inherit from")
    {
        screens_text file(sample);
        CHECK(file.accepted == 4);
        CHECK(file.problems.empty());
        CHECK(file.registry.screens().size() == 4);

        CHECK(file.registry.find("kind_hud") == nullptr); // заготовка - не экран
        CHECK(file.registry.find("kind_game") == nullptr);
        CHECK(file.registry.find("nothing") == nullptr);
        CHECK(file.registry.find(nullptr) == nullptr);

        const screen::Blueprint* hud = file.registry.find("hud");
        REQUIRE(hud != nullptr);
        CHECK(hud->document == "hud/hud.rml");
        CHECK(hud->layer == screen::Layer::hud); // слой и ввод пришли от заготовки
        CHECK(hud->passive);
        CHECK(hud->models.size() == 3);
        CHECK(hud->actions.empty());

        const screen::Blueprint* inventory = file.registry.find("inventory");
        REQUIRE(inventory != nullptr);
        CHECK(inventory->layer == screen::Layer::game);
        CHECK_FALSE(inventory->passive);
        CHECK(inventory->title == "backpack");

        // описание без заготовки: окно игры с курсором
        const screen::Blueprint* bare = file.registry.find("bare");
        REQUIRE(bare != nullptr);
        CHECK(bare->layer == screen::Layer::game);
        CHECK_FALSE(bare->passive);
        CHECK(bare->models.empty());
        CHECK(bare->title.size() == 0);

        // поиск по документу - так реализатор узнаёт экран открытого документа
        CHECK(file.registry.by_document("trade/trade.rml") == file.registry.find("trade"));
        CHECK(file.registry.by_document("trade/other.rml") == nullptr);

        file.registry.clear();
        CHECK(file.registry.screens().empty());
        CHECK(file.registry.find("hud") == nullptr);
    }

    TEST_CASE("the description is the rights of a screen: what it may read and what it may ask for")
    {
        screens_text file(sample);
        const screen::Blueprint* inventory = file.registry.find("inventory");
        const screen::Blueprint* trade = file.registry.find("trade");
        const screen::Blueprint* hud = file.registry.find("hud");
        REQUIRE(inventory != nullptr);
        REQUIRE(trade != nullptr);
        REQUIRE(hud != nullptr);

        CHECK(inventory->reads("actor"));
        CHECK(inventory->reads("inventory"));
        CHECK_FALSE(inventory->reads("trade"));
        CHECK_FALSE(inventory->reads("Inventory")); // имена - с учётом регистра
        CHECK_FALSE(inventory->reads(nullptr));
        CHECK(inventory->may_send("inventory"));
        CHECK_FALSE(inventory->may_send("trade"));

        // HUD только показывает: намерений у него нет
        CHECK(hud->reads("minimap"));
        CHECK_FALSE(hud->may_send("inventory"));
        CHECK_FALSE(hud->may_send(""));

        // список разобран без пробелов, пустых элементов и повторов
        REQUIRE(trade->models.size() == 2);
        CHECK(trade->models[0] == "trade");
        CHECK(trade->models[1] == "actor");
        CHECK(trade->may_send("trade"));
        CHECK(trade->may_send("inventory"));
    }

    TEST_CASE("a broken description is skipped with a reason; the other screens are loaded")
    {
        screens_text file("[good]\r\n"
                          "document = a/a.rml\r\n"
                          "[bad_layer]\r\n"
                          "document = b/b.rml\r\n"
                          "layer = sky\r\n"
                          "[bad_input]\r\n"
                          "document = c/c.rml\r\n"
                          "input = gamepad\r\n"
                          "[same_document]\r\n"
                          "document = a/a.rml\r\n"
                          "[also_good]\r\n"
                          "document = d/d.rml\r\n"
                          "layer = loading\r\n"
                          "input = passive\r\n");
        CHECK(file.accepted == 2);
        CHECK(file.registry.find("good") != nullptr);
        CHECK(file.registry.find("also_good") != nullptr);
        CHECK(file.registry.find("bad_layer") == nullptr);
        CHECK(file.registry.find("bad_input") == nullptr);
        CHECK(file.registry.find("same_document") == nullptr); // один документ - один экран

        REQUIRE(file.problems.size() == 3);
        CHECK(file.has_problem("[bad_layer]"));
        CHECK(file.has_problem("'sky'"));
        CHECK(file.has_problem("[bad_input]"));
        CHECK(file.has_problem("'gamepad'"));
        CHECK(file.has_problem("[same_document]"));
        CHECK(file.has_problem("'good'")); // кто занял документ

        // повторная загрузка тех же описаний в тот же реестр ничего не удваивает
        xr_vector<xr_string> again;
        CHECK(file.registry.load(file.ini, again) == 0);
        CHECK(file.registry.screens().size() == 2);
        CHECK(again.size() == 5); // три прежние причины и два «уже есть»
    }

    TEST_CASE("layers go from the HUD up to the loading screen")
    {
        using screen::Layer;
        CHECK(Layer::hud < Layer::game);
        CHECK(Layer::game < Layer::dialog);
        CHECK(Layer::dialog < Layer::menu);
        CHECK(Layer::menu < Layer::loading);

        for (u32 i = 0; i < u32(Layer::count); ++i)
        {
            Layer parsed = Layer::count;
            REQUIRE(screen::parse_layer(screen::layer_name(Layer(i)), parsed)); // имя <-> слой в обе стороны
            CHECK(parsed == Layer(i));
        }
        Layer untouched = Layer::menu;
        CHECK_FALSE(screen::parse_layer("HUD", untouched)); // имена слоёв - строчными
        CHECK_FALSE(screen::parse_layer("", untouched));
        CHECK_FALSE(screen::parse_layer(nullptr, untouched));
        CHECK(untouched == Layer::menu);
    }

    TEST_CASE("descriptions are checked against what the game has registered")
    {
        screens_text file(sample);
        const xr_vector<shared_str> models = { "hud", "minimap", "statics", "actor", "inventory", "trade" };
        const xr_vector<shared_str> actions = { "inventory", "trade" };

        xr_vector<xr_string> problems;
        CHECK(file.registry.check(models, actions, problems) == 0);
        CHECK(problems.empty());

        // игра без мини-карты и без торговли: описания, которые на них ссылаются, названы поимённо
        const xr_vector<shared_str> fewer_models = { "hud", "statics", "actor", "inventory", "trade" };
        const xr_vector<shared_str> fewer_actions = { "inventory" };
        CHECK(file.registry.check(fewer_models, fewer_actions, problems) == 2);
        REQUIRE(problems.size() == 2);
        CHECK(problems[0].find("[hud]") != xr_string::npos);
        CHECK(problems[0].find("'minimap'") != xr_string::npos);
        CHECK(problems[1].find("[trade]") != xr_string::npos);
        CHECK(problems[1].find("'trade'") != xr_string::npos);
    }
}
} // namespace ui_screen_test
