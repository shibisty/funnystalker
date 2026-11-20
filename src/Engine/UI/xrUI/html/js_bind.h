#pragma once
// net966 (U3, doc/ui_plan.md): привязка QuickJS-ng <-> RmlUi - DOM-подмножество, модели данных, модули, таймеры.
// Внутренний заголовок показа xrUICore (снаружи не виден).
#include <RmlUi/Core.h>
#include "html_ui.h" // net990

struct JSContext;

namespace xray::ui::js
{
bool init(); // движок JS, классы, глобальные объекты, загрузчик модулей
void shutdown(); // после удаления контекста RmlUi (слушатели уже отцеплены)
void reset(); // ui_reload: модели, таймеры, контекст JS - заново (документы уже закрыты)
void set_context(Rml::Context* context); // контекст RmlUi для моделей данных
void frame(); // таймеры, requestAnimationFrame, задания Promise; зовётся до Update контекста
void document_closed(Rml::ElementDocument* doc); // net1442: снять таймеры и подписки документа на модели игры
void after_update(); // отпустить временные значения моделей
Rml::ElementInstancer* document_instancer(); // "body" - документ со скриптами JS
Rml::EventListener* inline_listener(const Rml::String& code, Rml::Element* element); // onclick="..."
JSContext* context();
// net969 (U4): данные игры (см. xrUI.h)
void game_register_model(const char* name, GameModelBuilder builder);
void game_register_actions(const char* ns, GameActionHandler handler);
void game_unregister(const char* name);
void game_touch(const char* name);
// net1443 (UI2c): права документа. access(документ, имя, намерение?) - false: документу это не положено (модель не
// отдаётся, намерение не исполняется, в JS - исключение). Документ nullptr - код не из документа (консоль, мост Lua).
using GameAccess = bool (*)(Rml::ElementDocument* doc, const char* name, bool action);
void set_game_access(GameAccess access);
// Что зарегистрировала игра: имена моделей и пространств намерений (для сверки с описаниями экранов).
void game_names(std::vector<std::string>& models, std::vector<std::string>& actions);
// net971 (U5.2)
void set_cvar_handlers(CvarGet get, CvarInfo info);
void set_cvar_list(CvarList list); // net994
void set_translator(Translator translator);
void run_code(const Rml::String& code, Rml::Element* self); // код JS (event = null, document - свой), для data-escape
const char* version();
} // namespace xray::ui::js
