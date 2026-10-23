// тот же каркас, другой main: игровой test/test.rml
#define main harness_main
#include "harness.cpp"
#undef main
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  struct Inst : Rml::EventListenerInstancer { Rml::EventListener* InstanceEventListener(const Rml::String& v, Rml::Element* e) override { return xray::ui::js::inline_listener(v, e); } } inst;
  Rml::Factory::RegisterEventListenerInstancer(&inst);
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {1920, 1080}); xray::ui::js::set_context(g_ctx);
  CHECK(xray::ui::ToggleDocument("test/test.rml")); auto* doc = g_docs.back().second; frames(3);
  auto rows = [&]{ Rml::ElementList l, o; doc->QuerySelectorAll(l, ".list div"); for (auto* e : l) if (!e->HasAttribute("data-for")) o.push_back(e); return o; };
  CHECK(rows().size() == 20);
  doc->GetElementById("add")->Click(); frames(1);
  CHECK(rows().size() == 21);
  rows()[3]->Click(); frames(1); CHECK(rows()[3]->IsClassSet("selected"));
  doc->GetElementById("drop")->Click(); frames(1); CHECK(rows().size() == 20);
  Rml::ElementList spans; doc->QuerySelectorAll(spans, ".row span");
  for (auto* e : spans) std::printf("span: %s\n", e->GetInnerRML().c_str());
  std::printf("clock: %s\n", doc->GetElementById("clock")->GetInnerRML().c_str());
  Rml::ElementList btns; doc->QuerySelectorAll(btns, "button"); btns[2]->Click(); frames(1);
  CHECK(g_docs.empty());
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown();
  std::printf(g_fail ? "FAILED %d\n" : "ALL OK\n", g_fail); return g_fail;
}
