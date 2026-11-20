#pragma once

// net1437 (UI2a, doc/ui_split_plan.md): блюпринт экрана - третье семейство блюпринтов (после объекта и содержимого).
//
// Экран интерфейса - это данные: какой документ RmlUi показать, какие модели показа он вправе читать, какие
// намерения вправе слать, на каком слое лежит и берёт ли ввод. Описания лежат в gamedata\ui\screens.ltx; секция с
// ключом `document` - экран, секция без него - заготовка для наследования (`[inventory]:kind_game`).
// Здесь - разбор описаний и реестр. Реализатор не знает ни одного экрана по имени: всё, что он знает, пришло отсюда.
// Зависит только от xrCore (CInifile, строки); подключается после него. Проверяется тестами (test_ui_screen.cpp).

namespace xray::ui::screen
{
// Слой: что поверх чего. Порядок в перечислении - порядок показа снизу вверх.
enum class Layer : u8
{
    hud,     // поверх мира, всегда под остальным
    game,    // окна игры: инвентарь, ПДА, разговор, торговля
    dialog,  // окно сообщения поверх окна игры
    menu,    // главное меню и его страницы
    loading, // экран загрузки - поверх всего
    count
};

inline pcstr layer_name(Layer layer)
{
    static constexpr pcstr names[] = { "hud", "game", "dialog", "menu", "loading" };
    return u32(layer) < u32(Layer::count) ? names[u32(layer)] : "?";
}

inline bool parse_layer(pcstr text, Layer& out)
{
    for (u32 i = 0; i < u32(Layer::count); ++i)
        if (text && 0 == xr_strcmp(text, layer_name(Layer(i))))
        {
            out = Layer(i);
            return true;
        }
    return false;
}

struct Blueprint
{
    shared_str name;               // имя экрана - имя секции
    shared_str document;           // путь от gamedata\ui: "inventory/inventory.rml"
    xr_vector<shared_str> models;  // модели показа, которые документ вправе читать
    xr_vector<shared_str> actions; // пространства намерений, которые документ вправе слать ("inventory", "lua")
    Layer layer{ Layer::game };
    bool passive{ false }; // не берёт ввод (HUD, загрузка); иначе - курсор и клавиши у документа
    shared_str title;      // пояснение для SDK и журнала

    bool reads(pcstr model) const
    {
        return contains(models, model);
    }

    bool may_send(pcstr action_namespace) const
    {
        return contains(actions, action_namespace);
    }

private:
    static bool contains(const xr_vector<shared_str>& list, pcstr value)
    {
        for (const shared_str& item : list)
            if (value && 0 == xr_strcmp(item.c_str(), value))
                return true;
        return false;
    }
};

class Registry
{
public:
    // Читает описания. Негодное описание пропускается, причина - строкой в problems (игра не останавливается:
    // сломанный экран мода не должен ронять остальные). Возвращает число принятых экранов.
    u32 load(const CInifile& ini, xr_vector<xr_string>& problems)
    {
        u32 accepted = 0;
        for (const CInifile::Sect* section : ini.sections())
        {
            const pcstr name = section->Name.c_str();
            if (!ini.line_exist(name, "document"))
                continue; // заготовка для наследования
            Blueprint screen;
            screen.name = name;
            screen.document = ini.r_string(name, "document");
            if (!screen.document.size())
            {
                problem(problems, name, "empty 'document'");
                continue;
            }
            const pcstr layer = ini.line_exist(name, "layer") ? ini.r_string(name, "layer") : "game";
            if (!parse_layer(layer, screen.layer))
            {
                problem(problems, name, "unknown layer", layer);
                continue;
            }
            const pcstr input = ini.line_exist(name, "input") ? ini.r_string(name, "input") : "cursor";
            if (0 == xr_strcmp(input, "passive"))
                screen.passive = true;
            else if (0 != xr_strcmp(input, "cursor"))
            {
                problem(problems, name, "unknown input (cursor or passive)", input);
                continue;
            }
            read_list(ini, name, "models", screen.models);
            read_list(ini, name, "actions", screen.actions);
            if (ini.line_exist(name, "title"))
                screen.title = ini.r_string_wb(name, "title"); // в кавычках - пробелы сохраняются

            if (find(name))
            {
                problem(problems, name, "duplicate screen name");
                continue;
            }
            if (const Blueprint* other = by_document(screen.document.c_str()))
            {
                problem(problems, name, "document is already used by screen", other->name.c_str());
                continue;
            }
            m_screens.push_back(screen);
            ++accepted;
        }
        return accepted;
    }

    void clear()
    {
        m_screens.clear();
    }

    const xr_vector<Blueprint>& screens() const
    {
        return m_screens;
    }

    const Blueprint* find(pcstr name) const
    {
        for (const Blueprint& screen : m_screens)
            if (name && 0 == xr_strcmp(screen.name.c_str(), name))
                return &screen;
        return nullptr;
    }

    const Blueprint* by_document(pcstr document) const
    {
        for (const Blueprint& screen : m_screens)
            if (document && 0 == xr_strcmp(screen.document.c_str(), document))
                return &screen;
        return nullptr;
    }

    // Сверка с тем, что умеет игра: модель или пространство намерений, которых никто не зарегистрировал, - опечатка
    // в описании либо экран под механизм, которого в этой сборке нет. Возвращает число замечаний.
    u32 check(const xr_vector<shared_str>& known_models, const xr_vector<shared_str>& known_actions, xr_vector<xr_string>& problems) const
    {
        u32 count = 0;
        for (const Blueprint& screen : m_screens)
        {
            for (const shared_str& model : screen.models)
                if (!known(known_models, model))
                    count += problem(problems, screen.name.c_str(), "unknown model", model.c_str());
            for (const shared_str& action : screen.actions)
                if (!known(known_actions, action))
                    count += problem(problems, screen.name.c_str(), "unknown action namespace", action.c_str());
        }
        return count;
    }

private:
    xr_vector<Blueprint> m_screens;

    static bool known(const xr_vector<shared_str>& list, const shared_str& value)
    {
        for (const shared_str& item : list)
            if (0 == xr_strcmp(item.c_str(), value.c_str()))
                return true;
        return false;
    }

    static u32 problem(xr_vector<xr_string>& problems, pcstr screen, pcstr what, pcstr value = nullptr)
    {
        xr_string text = "screen [";
        text += screen;
        text += "]: ";
        text += what;
        if (value)
        {
            text += " '";
            text += value;
            text += "'";
        }
        problems.push_back(text);
        return 1;
    }

    // Список через запятую; пустые элементы и повторы отбрасываются.
    static void read_list(const CInifile& ini, pcstr section, pcstr key, xr_vector<shared_str>& out)
    {
        if (!ini.line_exist(section, key))
            return;
        const pcstr list = ini.r_string(section, key);
        const int count = _GetItemCount(list);
        for (int i = 0; i < count; ++i)
        {
            string128 item;
            _GetItem(list, i, item);
            if (!item[0])
                continue;
            bool repeated = false;
            for (const shared_str& existing : out)
                repeated = repeated || 0 == xr_strcmp(existing.c_str(), item);
            if (!repeated)
                out.push_back(item);
        }
    }
};
} // namespace xray::ui::screen
