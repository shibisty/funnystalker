#define main harness_main
#include "harness.cpp"
#undef main
#include <string>
static std::string g_last;
static bool act(const char* a, const char* args) { g_last = std::string(a) + " " + args; return true; }
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_actions("lua", act);
  CHECK(xray::ui::ToggleDocument("numpad/numpad.rml")); auto* doc = g_docs.back().second; frames(3);
  auto q = [&](const char* sel) { Rml::ElementList l; doc->QuerySelectorAll(l, sel); return l; };
  auto b = q(".keys button"); b[6]->Click(); b[7]->Click(); b[10]->Click(); frames(1); // 1 2 0
  g_ctx->ProcessKeyDown(Rml::Input::KI_NUMPAD5, 0); g_ctx->ProcessKeyDown(Rml::Input::KI_9, 0); g_ctx->ProcessKeyDown(Rml::Input::KI_BACK, 0); frames(1);
  std::printf("screen=%s\n", q(".screen")[0]->GetInnerRML().c_str()); CHECK(q(".screen")[0]->GetInnerRML() == "1205");
  g_ctx->ProcessKeyDown(Rml::Input::KI_RETURN, 0); frames(1); std::printf("enter: %s\n", g_last.c_str());
  CHECK(g_last == "call {\"fn\":\"rml_bridge.numpad_result\",\"arg\":\"1205\"}");
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
