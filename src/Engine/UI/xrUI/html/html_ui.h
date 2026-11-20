#pragma once
// net990 (U7.0): показ интерфейса xrUICore - бывший модуль xrUI (RmlUi + QuickJS-ng) слит в xrUICore (xrUICore/html/),
// старый рендер интерфейса уходит (doc/ui_plan.md, U7). Пространство имён - прежнее, xray::ui.
// net747 (U1, doc/ui_plan.md): новый интерфейс клиента - RmlUi (документы RML/RCSS) + QuickJS-ng (скрипты).
// Только клиент: сервер (-headless) модуль не поднимает. Ключ -noui_rml выключает его целиком.
// U1 - библиотеки, шрифты, движок JS; отрисовка и ввод - U2, привязка JS - U3.

#include "Core/xrCore/xr_types.h"

// net1169: тот же XRUI_API, что в ui_defs.h (определение совпадает дословно - без C4005); ui_defs.h сюда не включать:
// html_ui.h виден движку и рендеру раньше заголовков виджетов (цикл через UIRender.h/Render.h).
#ifndef XRUI_API
#    ifdef XRAY_STATIC_BUILD
#        define XRUI_API
#    else
#        ifdef XRUI_EXPORTS
#            define XRUI_API XR_EXPORT
#        else
#            define XRUI_API XR_IMPORT
#        endif
#    endif
#endif
class IRmlRender; // net965 (U2): Include/xrRender/RmlRender.h
class IUserInterface; // net990: xrEngine/IUserInterface.h

namespace xray::ui
{
struct Info
{
    pcstr rmlui;   // версия RmlUi
    pcstr quickjs; // версия QuickJS-ng
    u32 fonts;     // загружено начертаний из gamedata\ui\fonts
    float init_ms; // время Initialize
    bool active;   // поднят (не -noui_rml и без ошибок)
};

// Поднять RmlUi, шрифты и движок JS. false - выключен ключом или не поднялся (причина - в логе).
XRUI_API bool Initialize();
// Освободить всё; повторный вызов и вызов без Initialize - ничего не делают.
XRUI_API void Shutdown();
XRUI_API bool IsActive();
XRUI_API Info GetInfo();

// net965 (U2): отрисовка и ввод. Рендер отдаёт IRmlRender (фабрика рендера); при сносе устройства - nullptr
// (xrUI отпускает у рендера всё и пересоздаёт по своим копиям, когда рендер вернётся).
XRUI_API void SetRender(::IRmlRender* render);
// Кадр интерфейса: Update + Render всех документов. Зовётся в оверлее кадра (до ImGui).
XRUI_API void Frame(int width, int height);
// Документ (путь от gamedata\ui, "test/test.rml"): открыть/закрыть. true - открыт после вызова.
XRUI_API bool ToggleDocument(pcstr path);
XRUI_API void CloseAll();
XRUI_API void Reload(); // ui_reload: закрыть, сбросить кэши стилей и шаблонов, открыть заново
XRUI_API void ToggleDebugger();
// Открыт ли документ, которому нужен ввод (сейчас - любой открытый).
XRUI_API bool WantsInput();
// Ввод (от приёмника движка). Координаты - пиксели окна; кнопки 0 - левая, 1 - правая, 2 - средняя;
// клавиши - коды SDL_Scancode.
XRUI_API void InputMouseMove(int x, int y);
// net968: мышь игры относительная (SDL) - курсор нового интерфейса свой: по смещениям, рисуется RmlUi
XRUI_API void InputMouseDelta(int dx, int dy);
XRUI_API void CenterCursor();
XRUI_API void InputMouseButton(int button, bool down);
XRUI_API void InputMouseWheel(float delta);
XRUI_API void InputKey(int scancode, bool down);
XRUI_API void InputText(pcstr utf8);
// Команды из документов без JS (onclick="console:..."): исполняет движок.
using CommandHandler = void (*)(pcstr command);
XRUI_API void SetCommandHandler(CommandHandler handler);

// net969 (U4): данные игры для документов. Модель - объект JSON (UTF-8), собирает игра по запросу; строка живёт
// до следующего вызова. JS: ui.game.model(имя) - модель данных, обновляется сама (опрос 10 раз в секунду и после
// действий; в JS уходит, только если JSON изменился). Действия: ui.game.act("ns.действие", {аргументы}) ->
// обработчик пространства имён ns (действие без "ns.", аргументы - JSON).
using GameModelBuilder = pcstr (*)();
using GameActionHandler = bool (*)(pcstr action, pcstr args_json);
XRUI_API void RegisterGameModel(pcstr name, GameModelBuilder builder);
XRUI_API void RegisterGameActions(pcstr ns, GameActionHandler handler);
XRUI_API void UnregisterGame(pcstr name); // модель и пространство действий с этим именем
XRUI_API void TouchGameModel(pcstr name); // пересобрать в ближайший кадр (nullptr - все)

// net971 (U5.2): консольные переменные и тексты для документов (меню, настройки).
// get - значение, как показывает консоль ("on", "1.000", имя токена), nullptr - нет такой;
// info - JSON {"type":"float|int|bool|token|string|action","min":..,"max":..,"tokens":["имя",...]}, nullptr - нет.
using CvarGet = pcstr (*)(pcstr name);
using CvarInfo = pcstr (*)(pcstr name);
XRUI_API void SetCvarHandlers(CvarGet get, CvarInfo info);
// net994: список консольных переменных по префиксам ("dg_,r2_,rs_") - JSON-массив имён (включённые команды, по алфавиту).
// JS: ui.cvar.list(["dg_", "r2_"]) - для расширенных настроек графики.
using CvarList = pcstr (*)(pcstr prefixes);
XRUI_API void SetCvarList(CvarList list);
// Перевод строки по id (таблица строк игры) в UTF-8; нет перевода - сам id. JS: ui.text(id).
using Translator = pcstr (*)(pcstr id);
XRUI_API void SetTranslator(Translator translator);
// Esc: верхний документ решает сам (<body data-escape="close | console:... | toggle:... | код JS">; без атрибута -
// закрыть). true - был документ.
XRUI_API bool HandleEscape();
// net977: клавиша игрового действия (имя из bind, напр. "active_jobs") - верхнему документу, если у <body> есть
// data-on-<действие> (то же, что data-escape: close / console: / toggle: / код JS). false - документу не нужна.
XRUI_API bool HandleGameAction(pcstr action);
// Открыт ли документ (путь, как в ToggleDocument).
XRUI_API bool IsDocumentOpen(pcstr path);

// net1438 (UI2b, doc/ui_split_plan.md): экраны - блюпринты из gamedata\ui\screens.ltx (screen/screen_blueprint.h).
// Игра открывает экран по имени; какой документ за ним стоит, знает только описание. Описания читаются при первом
// обращении и перечитываются по ui_reload. Экрана с таким именем нет - отказ и одна строка в лог на имя.
XRUI_API bool OpenScreen(pcstr name);   // открыть, если ещё не открыт; true - открыт после вызова
XRUI_API void CloseScreen(pcstr name);  // закрыть, если открыт
XRUI_API bool IsScreenOpen(pcstr name);
XRUI_API void ReloadScreens();          // перечитать описания
XRUI_API void LogScreens();             // консоль ui_screens: перечень экранов и что из них открыто
// net971: рендер рисует новый интерфейс (DG) и он поднят - иначе меню и окна - старые
XRUI_API bool CanRender();

// net990 (U7.0): связь с движком (кадр, устройство, ввод, консоль) - бывший xrEngine/rml_ui.cpp, теперь здесь
// (html/engine_link.cpp). Движок знает только IUserInterface; модуль игры ставит g_pUserInterface при загрузке.
XRUI_API IUserInterface* EngineLink();
} // namespace xray::ui
