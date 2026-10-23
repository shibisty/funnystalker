
#include "inv_lib.cpp"

static void dump(Rml::Element* e, int depth) {
  auto o = e->GetAbsoluteOffset(Rml::BoxArea::Border); auto b = e->GetBox().GetSize(Rml::BoxArea::Border);
  std::printf("%*s%s%s%s disp=%d pos=(%.0f,%.0f) size=(%.0f,%.0f)\n", depth*2, "", e->GetTagName().c_str(), e->GetId().empty()?"":("#"+e->GetId()).c_str(),
    e->GetClassNames().empty()?"":("."+e->GetClassNames()).c_str(), (int)e->GetComputedValues().display(), o.x, o.y, b.x, b.y);
  if (depth < 6) for (int i = 0; i < e->GetNumChildren() && i < 6; ++i) dump(e->GetChild(i), depth+1);
}
int main() {
  NullRender r; Sys s; Files f;
  Rml::SetRenderInterface(&r); Rml::SetSystemInterface(&s); Rml::SetFileInterface(&f);
  Rml::Initialise(); Rml::LoadFontFace("PT_Sans-Web-Regular.ttf", true);
  Rml::Factory::RegisterElementInstancer("body", xray::ui::js::document_instancer());
  xray::ui::js::init(); g_ctx = Rml::CreateContext("main", {2456, 1382}); g_ctx->SetDensityIndependentPixelRatio(1382/1080.f); xray::ui::js::set_context(g_ctx);
  xray::ui::js::game_register_model("actor", build_actor); xray::ui::js::game_register_model("inventory", build_inv); xray::ui::js::game_register_actions("inventory", act);
  xray::ui::ToggleDocument("inventory/inventory.rml"); auto* doc = g_docs.back().second; frames(3);
  dump(doc, 0);
  Rml::RemoveContext("main"); xray::ui::js::shutdown(); Rml::Shutdown(); return 0;
}
