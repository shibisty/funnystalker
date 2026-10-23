#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string it(int id, const char* n, int price, int count, bool blocked = false) {
  char b[512]; std::snprintf(b, sizeof b, R"({"id":%d,"name":"%s","icon":"0 0 100 50","icon_w":2,"icon_h":1,"count":%d,"price":%d,"weight":1.2,"condition":0.9,"desc":"Описание","blocked":%s})", id, n, count, price, blocked?"true":"false"); return b; }
static std::string trade_json = std::string(R"({"present":true,"mode":"trade","actor_name":"Дегтярёв","partner_name":"Борода","actor_money":1000,"partner_money":5000,"offer_price":300,"want_price":900,"actor_weight":20,"actor_max_weight":50,"message":"","actor_bag":[)") + it(1,"ПМ",200,1) + "," + it(2,"Квест",0,1,true) + R"(],"actor_offer":[)" + it(3,"Медуза",300,1) + R"(],"partner_offer":[)" + it(4,"Аптечка",300,3) + R"(],"partner_bag":[)" + it(5,"АКМ",2000,1) + "]}";
static std::string search_json = std::string(R"({"present":true,"mode":"search","actor_name":"Дегтярёв","partner_name":"Тайник","actor_money":1000,"partner_money":0,"offer_price":0,"want_price":0,"actor_weight":20,"actor_max_weight":50,"message":"","actor_bag":[)") + it(1,"ПМ",0,1) + R"(],"actor_offer":[],"partner_offer":[],"partner_bag":[)" + it(7,"Хлеб",0,2) + "]}";
static std::string g_json = trade_json, g_last;
static const char* tb() { return g_json.c_str(); }
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("trade", tb); xray::ui::js::game_register_actions("trade", act);
  CHECK(xray::ui::ToggleDocument("trade/trade.rml")); auto* doc = g_docs.back().second; frames(4);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  int nv = 0; for (auto* c : q(".col")) if (c->IsVisible(true)) ++nv; std::printf("trade: cols %d rows %zu\n", nv, q(".row").size());
  for (auto* h : q(".head")) std::printf(" head: %s\n", h->GetInnerRML().c_str());
  auto rows = q(".row"); rows[0]->DispatchEvent("dblclick", Rml::Dictionary()); frames(1); std::printf("dbl bag: %s\n", g_last.c_str()); CHECK(g_last == "move {\"id\":1,\"to\":1}");
  rows[4]->DispatchEvent("dblclick", Rml::Dictionary()); frames(1); std::printf("dbl pbag: %s\n", g_last.c_str()); CHECK(g_last == "move {\"id\":5,\"to\":2}");
  rows[3]->DispatchEvent("dragstart", Rml::Dictionary()); q(".col")[3]->DispatchEvent("dragdrop", Rml::Dictionary()); frames(1); std::printf("drag poffer->pbag: %s\n", g_last.c_str());
  rows[0]->Click(); frames(1); std::printf("info: %s\n", q(".info b")[0]->GetInnerRML().c_str());
  std::printf("blocked row class: %d\n", rows[1]->IsClassSet("blocked"));
  for (auto* e : q(".sum div")) if (e->IsVisible(true)) std::printf(" sum: %s\n", e->GetInnerRML().c_str());
  eval_str("tr.perform()"); frames(1); std::printf("perform: %s\n", g_last.c_str());
  g_json = search_json; xray::ui::js::game_touch("trade"); frames(3);
  nv = 0; for (auto* c : q(".col")) if (c->IsVisible(true)) ++nv; std::printf("search: cols %d\n", nv);
  rows = q(".row"); for (auto* r : rows) std::printf(" row vis=%d %s\n", r->IsVisible(true), r->GetElementById("") ? "" : "");
  q(".row")[1]->DispatchEvent("dblclick", Rml::Dictionary()); frames(1); std::printf("search dbl: %s\n", g_last.c_str());
  eval_str("tr.takeAll()"); frames(1); std::printf("take: %s\n", g_last.c_str());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
