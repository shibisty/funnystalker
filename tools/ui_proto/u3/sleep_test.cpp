#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_json = R"x({"hour":22,"minute":5,"bleeding":false,"radiation":false})x";
static std::string g_last;
static const char* sb() { return g_json.c_str(); }
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("sleep", sb); xray::ui::js::game_register_actions("lua", act);
  CHECK(xray::ui::ToggleDocument("sleep/sleep.rml")); auto* doc = g_docs.back().second; frames(3);
  auto q = [&](const char* sel) { Rml::ElementList l; doc->QuerySelectorAll(l, sel); return l; };
  std::printf("label=%s wake=%s\n", q(".hours")[0]->GetInnerRML().c_str(), q(".wake")[0]->GetInnerRML().c_str());
  static_cast<Rml::ElementFormControl*>(q("#hours")[0])->SetValue("5"); frames(2);
  std::printf("label=%s wake=%s\n", q(".hours")[0]->GetInnerRML().c_str(), q(".wake")[0]->GetInnerRML().c_str());
  CHECK(q(".wake")[0]->GetInnerRML() == "Проснуться в 03:05");
  eval_str("sl.go()"); frames(1); std::printf("go: %s\n", g_last.c_str()); CHECK(g_last == "call {\"fn\":\"rml_bridge.sleep_go\",\"arg\":\"5\"}");
  frames(1); // документ закрыл себя сам (document.close)
  g_json = R"x({"hour":22,"minute":5,"bleeding":true,"radiation":false})x";
  CHECK(xray::ui::ToggleDocument("sleep/sleep.rml")); doc = g_docs.back().second; frames(3);
  for (auto* e : q(".warn")) if (e->IsVisible(true)) std::printf("warn: %s\n", e->GetInnerRML().c_str());
  eval_str("sl.cancel()"); frames(1); std::printf("cancel: %s\n", g_last.c_str());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
