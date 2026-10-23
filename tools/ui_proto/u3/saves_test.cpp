#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_json = R"x({"list":[{"name":"alexander - quicksave","time":"23.10.2026 10:00","shot":"/textures/alexander - quicksave.dds"},{"name":"alexander - выброс","time":"22.10.2026 09:00","shot":""}],"info":{"name":"","level":"","game_time":"","health":0,"valid":false}})x";
static std::string g_last; static int n_act = 0;
static const char* sb() { return g_json.c_str(); }
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; ++n_act;
  if (!strcmp(a, "select")) g_json.replace(g_json.find("\"info\""), std::string::npos, R"x("info":{"name":"alexander - quicksave","level":"Затон","game_time":"12.10.2012 14:00","health":0.85,"valid":true}})x");
  return true; }
int run(const char* mode) {
  CHECK(xray::ui::ToggleDocument("menu/saves.rml")); auto* doc = g_docs.back().second; frames(4);
  auto q = [&](const char* sel) { Rml::ElementList l, o; doc->QuerySelectorAll(l, sel); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  std::printf("[%s] h1: %s, rows %zu, first act: %s\n", mode, q("h1")[0]->GetInnerRML().c_str(), q(".row").size(), g_last.c_str());
  q(".row")[0]->Click(); std::this_thread::sleep_for(std::chrono::milliseconds(120)); frames(3);
  std::printf("pick: %s | shot img %zu src=%s\n", g_last.c_str(), q(".shot img").size(), q(".shot img").size() ? q(".shot img")[0]->GetAttribute<Rml::String>("src","?").c_str() : "-");
  for (auto* e : q(".facts div")) if (e->IsVisible(true)) std::printf(" fact: %s\n", e->GetInnerRML().c_str());
  if (!strcmp(mode, "load")) { q(".row")[0]->DispatchEvent("dblclick", Rml::Dictionary()); frames(1); std::printf("dbl: %s\n", g_last.c_str()); }
  else {
    auto in = q("#newname"); std::printf("name input value=%s\n", in.size() ? static_cast<Rml::ElementFormControl*>(in[0])->GetValue().c_str() : "-");
    eval_str("sv.save()"); frames(1); std::printf("save existing -> confirm=%s last=%s\n", eval_str("sv.confirm").c_str(), g_last.c_str());
    eval_str("sv.save()"); frames(1); std::printf("save confirmed: %s\n", g_last.c_str());
  }
  eval_str("sv.askDelete()"); frames(1); std::printf("confirm: %s\n", eval_str("sv.confirm").c_str()); eval_str("sv.del()"); frames(1); std::printf("del: %s\n", g_last.c_str());
  xray::ui::ToggleDocument("menu/saves.rml"); frames(1); return 0; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("saves", sb); xray::ui::js::game_register_actions("saves", act);
  eval_str("window.savesMode = 'load'"); run("load");
  eval_str("window.savesMode = 'save'"); run("save");
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
