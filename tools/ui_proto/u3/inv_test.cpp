#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_actor_json = R"({"present":true,"name":"Меченый","health":0.8,"power":0.5,"radiation":0.1,"bleeding":0,"satiety":0.7,"psy":1,"money":1500,"weight":12.5,"max_weight":50,"active_slot":2})";
static int g_items = 3;
static std::string g_inv;
static const char* build_actor() { return g_actor_json.c_str(); }
static const char* build_inv() {
  g_inv = R"({"present":true,"money":1500,"weight":12.5,"max_weight":50,"items":[)";
  for (int i = 0; i < g_items; ++i) {
    if (i) g_inv += ",";
    g_inv += "{\"id\":" + std::to_string(100 + i) + R"(,"section":"medkit","name":"Аптечка )" + std::to_string(i) +
      R"(","icon":"0 0 50 50","icon_w":1,"icon_h":1,"weight":0.5,"cost":300,"condition":1,"place":")" + (i == 0 ? "slot" : "ruck") +
      R"(","slot":0,"base_slot":0,"count":1,"usable":true})";
  }
  g_inv += "]}"; return g_inv.c_str(); }
static std::string g_last;
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; if (!strcmp(a, "drop")) --g_items; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("actor", build_actor);
  xray::ui::js::game_register_model("inventory", build_inv);
  xray::ui::js::game_register_actions("inventory", act);
  CHECK(xray::ui::ToggleDocument("inventory/inventory.rml")); auto* doc = g_docs.back().second; frames(3);
  auto items = [&]{ Rml::ElementList l, o; doc->QuerySelectorAll(l, ".item"); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  CHECK(items().size() == 3);
  Rml::ElementList spans; doc->QuerySelectorAll(spans, ".stat span"); for (auto* e : spans) std::printf("stat: %s\n", e->GetInnerRML().c_str());
  Rml::ElementList imgs; doc->QuerySelectorAll(imgs, ".item img"); std::printf("img rect: %s\n", imgs.size() > 1 ? imgs[1]->GetAttribute<Rml::String>("rect", "?").c_str() : "-");
  items()[1]->Click(); frames(1);
  CHECK(items()[1]->IsClassSet("selected"));
  Rml::ElementList btns; doc->QuerySelectorAll(btns, "button");
  std::printf("buttons: %zu, disabled0=%d\n", btns.size(), btns[0]->HasAttribute("disabled"));
  btns[4]->Click(); frames(1); // drop
  std::printf("last action: %s\n", g_last.c_str());
  CHECK(g_last == "drop {\"id\":101}");
  std::this_thread::sleep_for(std::chrono::milliseconds(120)); frames(2);
  CHECK(items().size() == 2);
  g_actor_json.replace(g_actor_json.find("1500"), 4, "1700"); std::this_thread::sleep_for(std::chrono::milliseconds(120)); frames(2);
  doc->QuerySelectorAll(spans, ".stat"); 
  Rml::ElementList st; doc->QuerySelectorAll(st, ".stat"); std::printf("money stat: %s\n", st[3]->GetInnerRML().c_str());
  CHECK(st[3]->GetInnerRML().find("1700") != std::string::npos);
  Rml::ElementList stt; doc->QuerySelectorAll(stt, ".status"); std::printf("status: %s\n", stt[0]->GetInnerRML().c_str());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
