#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string up(const char* id, const char* name, int col, int row, const char* state) {
  char b[400]; std::snprintf(b, sizeof b, R"({"id":"%s","name":"%s","text":"Описание %s","icon":"/textures/ui/ui_actor_upgrades_1.dds","icon_rect":"0 0 100 70","col":%d,"row":%d,"state":"%s","prereq":"Цена: 1500 RU"})", id, name, name, col, row, state); return b; }
static std::string g_json = std::string(R"({"present":true,"actor_name":"Дегтярёв","partner_name":"Азот","actor_money":5000,"message":"","items":[{"id":10,"name":"АКМ","icon":"0 0 250 100","icon_w":5,"icon_h":2,"condition":0.7,"can_upgrade":true},{"id":11,"name":"Куртка","icon":"0 0 100 150","icon_w":2,"icon_h":3,"condition":0.5,"can_upgrade":false}],"cur":{"id":10,"name":"АКМ","condition":0.7,"can_repair":true,"desc":"Автомат","upgrades":[)")
  + up("up_a1","Ствол 1",0,0,"installed") + "," + up("up_a2","Ствол 2",0,1,"ok") + "," + up("up_b1","Приклад",2,0,"parents") + "," + up("up_b2","Магазин",2,1,"money") + "]}}";
static std::string g_last;
static const char* ub() { return g_json.c_str(); }
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("upgrade", ub); xray::ui::js::game_register_actions("upgrade", act);
  CHECK(xray::ui::ToggleDocument("upgrade/upgrade.rml")); auto* doc = g_docs.back().second; frames(4);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  std::printf("items %zu, cols %zu, cells %zu, h2 %s\n", q(".row").size(), q(".col").size(), q(".cell").size(), q(".scheme h2")[0]->GetInnerRML().c_str());
  for (auto* c : q(".cell")) std::printf(" cell installed=%d ok=%d blocked=%d\n", c->IsClassSet("installed"), c->IsClassSet("ok"), c->IsClassSet("blocked"));
  q(".row")[1]->Click(); frames(1); std::printf("pick item: %s\n", g_last.c_str());
  q(".cell")[1]->Click(); frames(2); std::printf("info: %s | %s | %s\n", q(".info h3")[0]->GetInnerRML().c_str(), q(".info .state")[0]->GetInnerRML().c_str(), q(".info .prereq")[0]->GetInnerRML().c_str());
  for (auto* b : q(".info button")) if (b->IsVisible(true) && b->GetInnerRML() == "Установить") b->Click(); frames(1); std::printf("install: %s\n", g_last.c_str());
  q(".cell")[3]->DispatchEvent("dblclick", Rml::Dictionary()); frames(1); std::printf("dbl: %s\n", g_last.c_str());
  for (auto* b : q(".meta button")) if (b->IsVisible(true)) b->Click(); frames(1); std::printf("repair: %s\n", g_last.c_str());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
