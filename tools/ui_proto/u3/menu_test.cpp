// net996: меню на левой половине экрана; настройки и сохранения - страницы на месте меню (меню прячется), назад - в меню
#define main harness_main
#include "harness.cpp"
#undef main
#include <map>
#include <string>
static std::string g_menu = R"x({"level":true,"can_save":true,"alife":true})x";
static const char* mb() { return g_menu.c_str(); }
static std::map<std::string, std::pair<std::string, std::string>> g_cv = {
  {"fov", {"55.", R"x({"type":"float","min":5,"max":180})x"}},
  {"dg_ssr", {"1", R"x({"type":"float","min":0,"max":4})x"}},
};
static std::string g_list;
static const char* cget(const char* n) { auto it = g_cv.find(n); return it == g_cv.end() ? nullptr : it->second.first.c_str(); }
static const char* cinfo(const char* n) { auto it = g_cv.find(n); return it == g_cv.end() ? nullptr : it->second.second.c_str(); }
static const char* clist(const char*) { g_list = "[\"dg_ssr\"]"; return g_list.c_str(); }
static const char* tr(const char* s) { return s; }
static const char* kbjson() { return R"({"capture":"","actions":[]})"; }
static bool kbact(const char*, const char*) { return true; }
static const char* sb() { return R"x({"list":[],"info":{"name":"","level":"","game_time":"","health":0,"valid":false}})x"; }
static bool sact(const char*, const char*) { return true; }
namespace xray::ui::js { void set_cvar_handlers(CvarGet, CvarInfo); void set_cvar_list(CvarList); void set_translator(Translator); }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::set_cvar_handlers(cget, cinfo); xray::ui::js::set_cvar_list(clist); xray::ui::js::set_translator(tr);
  xray::ui::js::game_register_model("menu", mb); xray::ui::js::game_register_model("keybinds", kbjson); xray::ui::js::game_register_actions("keybinds", kbact);
  xray::ui::js::game_register_model("saves", sb); xray::ui::js::game_register_actions("saves", sact);
  CHECK(xray::ui::ToggleDocument("menu/main.rml")); auto* menu = g_docs.back().second; frames(4);
  auto vis = [](Rml::ElementDocument* d, const char* sel) { Rml::ElementList l; d->QuerySelectorAll(l, sel); for (auto* e : l) if (e->IsVisible(true)) return e; return (Rml::Element*)nullptr; };
  auto* pane = vis(menu, ".halfpane"); auto* bd = vis(menu, ".backdrop");
  std::printf("menu: pane %s w=%.0f x=%.0f, backdrop visible=%d\n", pane ? "yes" : "no", pane ? pane->GetOffsetWidth() : 0, pane ? pane->GetAbsoluteLeft() : 0, bd != nullptr);
  CHECK(pane && std::abs(pane->GetOffsetWidth() - 960) < 2 && !bd); // в игре - половина экрана, фон не затемнён
  // настройки - страница на месте меню
  eval_str("menu.options()"); for (int i = 0; i < 6; ++i) frames(1);
  auto* opt = g_docs.back().second;
  std::printf("options open: menu pane visible=%d, options pane=%d, crumb='%s', pages=%zu\n", vis(menu, ".halfpane") != nullptr, vis(opt, ".halfpane") != nullptr,
    vis(opt, ".crumb .cur") ? vis(opt, ".crumb .cur")->GetInnerRML().c_str() : "-", [&]{ Rml::ElementList l; opt->QuerySelectorAll(l, "button.page"); return l.size(); }());
  CHECK(!vis(menu, ".halfpane") && vis(opt, ".halfpane") && !vis(opt, ".backdrop"));
  { Rml::ElementList l; opt->QuerySelectorAll(l, "button.page"); CHECK(l.size() == 7); if (l.size() > 3) l[3]->Click(); } // «Графика: все»
  for (int i = 0; i < 4; ++i) frames(1);
  std::printf("page: crumb='%s' tab=%s secs=%zu\n", vis(opt, ".crumb .cur")->GetInnerRML().c_str(), eval_str("opt.tab").c_str(), [&]{ Rml::ElementList l; opt->QuerySelectorAll(l, ".sec"); return l.size(); }());
  CHECK(eval_str("opt.tab") == "advanced");
  eval_str("opt.back()"); for (int i = 0; i < 3; ++i) frames(1);
  std::printf("back: tab='%s' pages=%zu\n", eval_str("opt.tab").c_str(), [&]{ Rml::ElementList l; opt->QuerySelectorAll(l, "button.page"); return l.size(); }());
  CHECK(eval_str("opt.tab") == "");
  eval_str("opt.back()"); for (int i = 0; i < 3; ++i) frames(1);
  std::printf("back again: options open=%d, menu pane visible=%d\n", xray::ui::IsDocumentOpen("menu/options.rml"), vis(menu, ".halfpane") != nullptr);
  CHECK(!xray::ui::IsDocumentOpen("menu/options.rml") && vis(menu, ".halfpane"));
  // сохранения - так же
  eval_str("menu.saves(null, 'load')"); for (int i = 0; i < 4; ++i) frames(1);
  auto* sv = g_docs.back().second;
  std::printf("saves open: menu pane=%d, saves pane=%d, crumb='%s'\n", vis(menu, ".halfpane") != nullptr, vis(sv, ".halfpane") != nullptr, vis(sv, ".crumb .cur") ? vis(sv, ".crumb .cur")->GetInnerRML().c_str() : "-");
  CHECK(!vis(menu, ".halfpane") && vis(sv, ".halfpane"));
  eval_str("sv.close()"); for (int i = 0; i < 3; ++i) frames(1);
  CHECK(vis(menu, ".halfpane") != nullptr);
  // без уровня - сплошной фон
  g_menu = R"x({"level":false,"can_save":false,"alife":false})x"; xray::ui::js::game_touch("menu"); for (int i = 0; i < 3; ++i) frames(1);
  std::printf("no level: backdrop visible=%d\n", vis(menu, ".backdrop") != nullptr); CHECK(vis(menu, ".backdrop") != nullptr);
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
