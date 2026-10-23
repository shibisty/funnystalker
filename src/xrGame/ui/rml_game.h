#pragma once
// net969 (U4, doc/ui_plan.md): данные игры для нового интерфейса (xrUI): модели "actor", "inventory" и действия
// "inventory.*". Модели - снимок состояния игрока на клиенте (его реплики: инвентарь и состояние актёра уже
// приходят с сервера), действия - те же события сервера, что шлёт старое меню (CUIActorMenu::SendEvent_*).
class CUIMessageBoxEx; // net973
class CUIMessageBox; // net989
struct GAME_NEWS_DATA; // net975
class CUITalkDialogWnd; // net978
class CUIActorMenu; // net980

namespace rml_game
{
void register_all(); // CGamePersistent: при создании
void unregister_all(); // и при уничтожении

// net971 (U5.2): главное меню на новом интерфейсе (ui_rml_menu 1 и рендер рисует RmlUi - DG)
extern int g_ui_rml_menu;
bool menu_enabled();
void menu_open(); // CMainMenu: вместо окна Lua ui_main_menu
void menu_close();

// net973 (U5.1): окна сообщений (CUIMessageBoxEx) на новом интерфейсе (ui_rml_msgbox 1). Старое окно остаётся
// логикой (кнопки, обратные вызовы), но не рисуется - вместо него документ gamedata\ui\dialogs\message_box.rml.
extern int g_ui_rml_msgbox;
bool msgbox_enabled();
void msgbox_show(::CUIMessageBoxEx* box);
void msgbox_hide(::CUIMessageBoxEx* box);
void msgbox_show_box(::CUIMessageBox* mb, const void* owner); // net989: окно с CUIMessageBox внутри (переход на уровень)
void msgbox_hide_owner(const void* owner);

// net975 (U5.3): HUD на новом интерфейсе (ui_rml_hud 1) - состояние, оружие, быстрые слоты, подсказка, сообщения ПДА.
// Документ gamedata\ui\hud\hud.rml - пассивный (ввод не забирает). Прицел, мини-карта, бустеры, артефакты - старые.
extern int g_ui_rml_hud;
bool hud_enabled();
void hud_frame(); // CUIGameCustom::Render: открыть/закрыть документ, обновить модель
void hud_close(); // CUIGameCustom: уровень выгружается
bool hud_news(const ::GAME_NEWS_DATA* news); // true - сообщение показал новый HUD

// net977 (U5.4): ПДА на новом интерфейсе (ui_rml_pda 1): задания, карта, журнал, персонаж и достижения. Старый
// CUIPdaWnd остаётся диалогом (пауза, клавиши, логика вкладок), но не рисуется; перехода в него нет (net991).
extern int g_ui_rml_pda;
bool pda_enabled();
void pda_show();
void pda_hide();
void game_frame();     // CUIGameCustom::OnFrame: отложенные действия интерфейса (окна, задания) - в кадре игры

// net978 (U5.5): разговор на новом интерфейсе (ui_rml_talk 1). Старое окно (CUITalkDialogWnd) ведёт диалог и держит
// копию показа (вопросы, реплики, кнопки), рисует - документ gamedata\ui\talk\talk.rml. Торговля - старая (U5.6).
extern int g_ui_rml_talk;
bool talk_enabled();
void talk_show(::CUITalkDialogWnd* wnd);
void talk_hide(::CUITalkDialogWnd* wnd);

// net979 (U5.6): инвентарь (режим «инвентарь» CUIActorMenu) на новом интерфейсе (ui_rml_inventory 1): слоты, пояс,
// рюкзак, перетаскивание, описание. Торговля, обыск, апгрейд - старые окна до следующих шагов.
extern int g_ui_rml_inventory;
bool inventory_enabled();
void inventory_show();
void inventory_hide();

// net980 (U5.6 ч. 2): торговля и обыск (CUIActorMenu mmTrade / mmDeadBodySearch) на новом интерфейсе (ui_rml_trade 1)
extern int g_ui_rml_trade;
bool trade_enabled();
void trade_show(::CUIActorMenu* menu);
void trade_hide(::CUIActorMenu* menu);

// net983 (U5 хвосты): экран загрузки на новом интерфейсе (ui_rml_loading 1) - gamedata\ui\loading\loading.rml.
// UILoadingScreen передаёт стадию, совет, логотип, ход; Draw рисует документ сам (кадр загрузки - вне обычного кадра).
extern int g_ui_rml_loading;
void loading_progress(int done, int total);
void loading_stage(pcstr title);
void loading_tip(pcstr header, pcstr number, pcstr tip);
void loading_logo(pcstr texture);
bool loading_draw(); // true - нарисовал новый интерфейс
void loading_hide();

// net988 (U6.2): прицел и подпись цели (CHUDTarget::Render) - снимком в модель hud: строки подписи, размеры прицела
extern int g_ui_rml_lua; // net988 (U6.3): окна Lua с портом на JS (rml_bridge.script)
void target_begin();
void target_line(pcstr text, u32 color);
void target_end(bool weapon_cross, float gap, float length, u32 color, float range, bool show_dist);
} // namespace rml_game
