#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_json = R"x({"progress":0.25,"stage":"Загрузка геометрии","header":"Совет","number":"№12","tip":"Носите с собой аптечки.","logo":"/textures/intro/intro_zaton.dds"})x";
static const char* lb() { return g_json.c_str(); }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("loading", lb);
  CHECK(xray::ui::ToggleDocument("loading/loading.rml")); auto* doc = g_docs.back().second; frames(3);
  auto q = [&](const char* sel) { Rml::ElementList l; doc->QuerySelectorAll(l, sel); return l; };
  CHECK(doc->HasAttribute("data-passive"));
  std::printf("bar=%s stage=%s tip=%s logo=%s\n", q(".bar div")[0]->GetProperty("width")->ToString().c_str(), q(".row span")[0]->GetInnerRML().c_str(), q(".txt")[0]->GetInnerRML().c_str(), q(".logo img")[0]->GetAttribute<Rml::String>("src","?").c_str());
  g_json = R"x({"progress":0.9,"stage":"Синхронизация","header":"","number":"","tip":"","logo":""})x"; xray::ui::js::game_touch("loading"); frames(2);
  std::printf("bar=%s stage=%s tipvis=%d\n", q(".bar div")[0]->GetProperty("width")->ToString().c_str(), q(".row span")[0]->GetInnerRML().c_str(), q(".tip")[0]->IsVisible(true));
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
